# What each check of the release gate shows

`verify.sh` runs the checks; this file says of each, under its name, what it proves, why it is there and what it does not
see. A run prints the name and one line. A document or a comment that means a check gives its name (`nudge.arm`), never a
line number: a name still finds its check when the file has moved.

    ./verify.sh STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT      the whole run
    ./verify.sh --list nudge                                the checks with "nudge" in name or title, and what each needs
    ./verify.sh --only nudge.arm                            that check alone, after what it needs built first
    ./verify.sh --only beatsync.sim STOCK EXPORT EXT DAT    one that needs the owner's files (with MDJ_REAL=DIR for the tracks)
    ./verify.sh --keep ...                                  the work folder stays, whatever the result
    ./check.sh                                              every check that needs nothing from outside the repository, and no root

- **A name** is SUBJECT.VARIANT. The subject is the test, the scenario or the thing checked. The variants: `host` (on this
  computer, often under the sanitizers in the same check), `asan` and `tsan` (a sanitizer build alone), `x32` (a 32-bit
  binary), `arm` (as compiled for the unit, under qemu-arm), `sim`, `sim_x32`, `sim_arm` (the player plays a scenario),
  `real` (the owner's tracks), `self` (a checker's own test), `build`. `source.*` reads the source itself, the last resort;
  `cost.*` counts ARM instructions.
- **A check that fails** says the step it ended at, with its values filled in, and the last lines its programs wrote. Its
  files stay in the work folder, whose path the run prints at its end. **That folder holds copies of the owner's files (his
  tracks, his library) and up to 6.3 GB: delete it when you have seen what you need.** A run that passes deletes its own.
- **A whole run needs 7 GB free** in `/tmp`, or where `TMPDIR` says, and refuses with less before it checks anything.
- **A run with `--only`** clears nothing and never exits 0, as a run with `MDJ_DEV=1`; neither does `--list`. The options stand
  before the inputs.
- **What this run cannot do** (no root, no qemu, no tracks) is a failure in a release run, never a silent gap: `need` and
  `pskip` in `verify.sh`. At its end a whole run holds what ran and what those lines named against `--list`, and
  `release/finish_release.sh` looks in its output for the PASS line of every check.

To add a check, put it where it belongs, not at the end, and give it a name and a text here:

    chk SUBJECT.VARIANT "what it shows, in one line" \
      "gcc ... -o '$W/thing_test' tests/thing_test.c &&
       '$W/thing_test' > '$W/thing_test.txt' &&
       grep -qx 'PASSED: 0 failure(s)' '$W/thing_test.txt' &&
       [ \$(grep -c '^  ok ' '$W/thing_test.txt') = 17 ]"

(A test in C says so with `player/tests/check.h`: a line for each check, and this last line.)

Each step on a line of its own, joined with `&&`: the one that fails is the one that is named. The program's words go into a file,
not into a pipe: a pipe's verdict is its reader's, so a program that says PASSED and then crashes or leaks would pass. (The
older checks that have a pipe keep it, with `kept` in it: what the program said is there when the check fails.) Where a check
uses what another one built and its command does not name the file, a comment above it says so: `# needs: NAME`. What the computer
must have where no `if` around the check asks for it, another says: `# has to have: root`. `--list` shows it, and `check.sh` goes by
it: a check that lacks the word fails there, on the computer of somebody who has only this repository. A checker with
a list of exceptions or with planted mistakes says their number in its last line, and `says FILE 'LINE'` pins that line. The text
begins with the rule and why it holds, then gives one pointer to the record. `tools/gate_checks.py` (the check `gate.names`)
fails on a check without a text, a text without a check, a name used twice, a program run before a check has built it, a
program's words lost in a pipe, a check that can be left out without a word or whose last step cannot fail, a line number used
as a name, and a name that no check has.

**A check of the source** is for what no test and no compiler can see. It asks for words, never for lines, so that a new layout
is nothing to it. Put what must hold under its name in `player/tests/testdata/source_words.txt`: these statements stand in this
function, these words stand so many times (the list's head says how; `python3 -I -B player/tests/csrc.py FUNCTION` shows a
function as it is written there). Count a name rather than forbid one way to use it: "never `late>`" lets `late>=` pass, "5 times
`late`" does not. Write the mistake that you mean beside the fact, "caught in FUNCTION: STATEMENT". The command says how many facts
they are, and `source.self` breaks each of them in every way and plants each mistake:

    chk source.VARIANT "what holds, in one line" \
      "words 3"

A planted fault (`player/tests/testdata/sync_faults.txt`, `deck_faults.txt`) is written in the same words: in this function this
statement goes, that one comes. `csrc.py --diff OLD NEW` says a change so.

The texts up to release A63 were the checks' titles; they were moved here word for word (FINDINGS Addendum 101). In them a
"leg" is a check, "l.N" a line of release A63's `verify.sh` (the table at the end gives its name), and `$NAME` a figure
that the check measures. "Leg N" counts in an older one: leg 118 is `logger.box`, leg 129 `deck.host`, leg 228 `player.host`,
legs 279 and 280 `beats.key_steps_3000` and `beats.key_steps_20000`, leg 378 `keylock.x32_splice`, leg 571
"source.frame_gate" (now `pass.$k`) and leg 837 `source.jump_plan_fixes`.

## 0. toolchain and inputs

### stock.image

the stock image is Gemini's 6.10 file (sha256 d0983e3f...)

When it fails: $ORIG is not Gemini's stock 6.10 file: stopping here (every later step builds on it and runs its rc.local
as root)

A wrong stock file ends the run at once, with exit code 1, whatever kind of run it is: every later check builds on it,
and the logger's and the add-on's checks run its rc.local as root.

### stock.export

The rekordbox export and one track's two analysis files, arguments 2 to 4. Without them the run stops here. Until
release A63 a run without them went on for 80 minutes and failed wherever one was needed (the quality review of
2026-12-22, its finding 12).

### vm_check.self
(l.80 until release A63)

tools/vm_quiet_check.py, run first above and again at the end (DECISIONS Q165: never the CDJ emulator beside a gate run
on the gate VM): its selftest: 254 cases, counted as they run (253 when not root): the matching of programs and folders,
on every program-and-folder pair the emulator's build started on the gate VM (2026-11-26), its two decks and its
run-time folders, each in /home/* and in /root, and on folders and programs that are not the emulator's; the gate side's
matching; the reading of /proc, on a fake one (a process whose program cannot be read seen by its folder, one whose
folder cannot be read by its program, one with neither, this process's own, and an entry that is not a process left
out); planted processes in a private footprint that no real check sees (one in each folder of that build, the two decks
by their program, the DSP library's, the JIT cache's and the data folders, another user's deck when root, a command that
only names them, a gate run, also with an option before its script); the emulator's entry scripts, on private clones
(passed with all four carrying the line; refused, naming the script: the line missing, on line 3, with a trailing space
or CRLF line ends, the first form left in beside it, plain or with the comment the gate VM's copy had, that commented
form alone, another line naming vm-exclusive, no shebang, a script missing, a directory or a fifo (refused unread, at
once), a symbolic link (to a device, to a patched script: not followed), one over 1 MiB; root's clone, another home's,
the second clone of two, a clone that is a dangling link; also through main()); the lock: held only through a descriptor
that holds it and VM_EXCLUSIVE_HELD=gate (refused: the variable alone, the other side's label, a descriptor of another
file or of the lock another holds, a descriptor of the lock let go, which the check does not take again, a lock that is
a dangling link or cannot be opened; never released), not installed, misconfigured, the extra lock (held, missing, never
instead of the real one), MDJ_VM_LOCK ignored, a development run's environment (MDJ_DEV=1, MDJ_CLEAR, MDJ_REAL) still
looked at; the ancestor test of vm-exclusive --holds cdj, on a fake /proc (the nearest ancestor holding the lock file's
flock exclusive through an open file of its own and started with VM_EXCLUSIVE_HELD=cdj: seen two up, past one that
cannot be read, past names that hold ') S 1 ('; not taken for one: without the caller's label cdj or a lock file, a
shared flock, a POSIX lock, the lock file open but not held, another file's flock, a holder started as the gate, without
the label or with gate first, a gate holder below a cdj one) and live through a Python hop that closes descriptor 9 (a
launcher holding the lock: seen; one with it open while another holds it: not); main()'s exit codes in every mode
(--ancestor-holds cdj 1 with no ancestor holding), also through the command line (a refusal there for the extra lock, or
on the gate VM for its own lock first); verify.sh's own lock block and its reading of the check, on a private lock
(taken exclusive for the whole run and recorded, reused from vm-exclusive gate; refused when held, when handed down by
the other side, when the check refuses or fails); verify.sh's last leg (once in §10, before its verdict: this check, a
FAIL when it refuses) and its leg for the installed copies (a pass when not installed or equal, a FAIL when a copy
differs or is missing), each run through verify.sh's own chk; nothing left running. Not pinned: the real paths,
/var/lib/mdj-vm and /usr/local/lib/mdj-vm, beyond verify.sh naming the same lock (only the gate VM has them;
tools/gatevm/test_gatevm.py, which install.sh and a §0 leg run, holds vm-exclusive.sh and this check to them); the
messages' wording, but for the reasons some cases name; the device in the lock's identity (no file of another device
with the lock's inode number is planted); the ancestor test's limit of 64 ancestors; vm-exclusive.sh, install.sh and
patch_emulator.sh (test_gatevm.py again); as a user, the check seeing other users' processes (no process of another user
can be planted).

### vm_check.refuses
(l.81 until release A63)

verify.sh itself refuses before any leg while a lock it must test is held (DECISIONS Q165): an extra lock,
MDJ_VM_EXTRA_LOCK, held by another (it can only add a refusal: the gate VM's own lock is never replaced or skipped);
exit 75, its refusal line last, no section begun

### gate.self

verify.sh is tried on planted checks, in a small tree with stand-ins for the gate VM's lock and the stock file. A check
that fails names the condition it ended at with its values, also one that prints nothing and one that had to fail and
did not (`! ...`), shows what its programs wrote or said into a pipe, and keeps every file; with an export that is not
the pinned one the reason stays, in the script's own words. An exit in a check ends that check alone, and a pipe ends
with its reader, also when a program leaves a child behind.

--only runs what it is asked for and what that needs, and never prints the last line that release/finish_release.sh
accepts; neither it nor --list exits 0; a wrong name or option, or one behind the inputs, runs nothing. A check on the
list that neither ran nor was refused by its name is a failure of the run, and gate_checks.py --log finds a line that
was cut out of a run's output. What SAFETY relies on and cannot run is a failure in a release run, a player check with
MDJ_CLEAR=player too; 256 failures do not read as exit code 0; a run without room for its files refuses before any
check; checks side by side are told in their order; two runs at once do not meet on a port, where they may have a
network of their own (root), and the step into it leaves no signal ignored that ends a program on the unit; a failure on
a busy machine says how busy it was, and how to ask that check again by itself; the caller's locale, sanitizer options
and variables change nothing; and tools/gate_checks.py finds each fault planted in names, texts and places. The look for
the line of each file of the player finds a new file in any folder, one that moved while its line did not, one that says
something else now, and one that says nothing.

check.sh is tried the same way: it names what nobody else can run and why, runs the rest, tells every failure and ends with 1
then, also one that the gate counts and tells without a check's name; runs a few that failed once more by themselves, and says
how many passed only then; takes no run and no list that broke off for a pass; and stops when a check of its quick part has
another name now. The step of setup.sh that puts the fonts where check.sh looks for them makes a private ~/.cache in a home
that has none, and leaves the mode of one that is there (release A65, Addendum 108 §2).

What it does not see: whether a check of the project is right. That is what each checker's own selftest and the mutants
of the addenda are for. FINDINGS Addendum 101.

### gate.names

tools/gate_checks.py --check: each name is used once, has the form SUBJECT.VARIANT and has its text in this document; no
text is without a check; a program that a check runs from the work folder was built by a check above it; what a program
says into a pipe is kept for a failure to show; and no current document, script or header calls a check by a line
number, or by a name that is none's; nor does a text in this document call one by a name that is none's. 25 of the 37
numbers that the files of release A63 used as current pointed at another check or at none (the quality review, its
finding 3).

A check stands where the script says whether it runs: by itself, under an `if`, whose other branch then names it in its
`need` or `pskip` line, or in a `for` over plain words. In a `case`, a `while`, a function, behind `&&` or in braces it
is a fault here, and so are a check without a name, a `pass` or `skip` that is not a check's, and a last step that
cannot fail (`...; echo done`). tools/gate_shell.py finds the commands of the script, wherever they stand on their
lines. What the script cannot tell, a condition whose `need` line nobody reaches, the run tells at its end: there every
check of --list has run or was refused by name.

No check takes the name of another's file in the work folder for its own, as a folder or in a variable: by itself it
passes, and in a whole run one of the two fails. That was so between two parts of release A64 when they were put
together: a program and a folder, both deck_san. And every command is a function of the script, a word of the shell or a
known program: when these parts were put together, one had taken away a function that another still called, and ten
checks could only fail.

Left as they were: the record (docs/FINDINGS*.md, docs/DECISIONS.md, logs/), the texts below that were titles, and two
numbers in firmware/instrument/static_rules.py, which is not touched for a comment.

### tests.all_run

tools/gate_checks.py --tests: every file of player/tests and its testdata is named by a check, or by a file that a check
runs. One that is only mentioned in a comment or an echo does not count, nor does a test that is built and that nothing
runs then. A file elsewhere whose name says that it is a test (test_*, *_test.*) has to be run too. What is run by hand
stands on a list with its reason, and the list's size is pinned. tests/mad_layers_test.c had been in the tree since
release A59 and nothing ran it (the quality review, its finding 7).

### gate_vm.tools
(l.82 until release A63)

tools/gatevm/test_gatevm.py (DECISIONS Q165; in tools/gatevm/ since release A60, FINDINGS Addendum 87 §7: the public
copy carries the whole gate): the lock's tools, each on a temporary copy with its paths moved: its cases: 76, counted as
they run and pinned (70 when not root): vm-exclusive: usage 64 (6); not installed 69 (the lock, for both modes; the
check); the command's exit code passes through (7 and 0); the command holds the lock (descriptor 9, VM_EXCLUSIVE_HELD);
who names it; the second side is refused 75 and named, the same side too, and taken once free; a background child keeps
the lock after the command ends, and frees it when it ends; --holds: 0 inside its own side (cdj, and gate), 1 inside the
other, outside, for the variable alone, for a descriptor of the lock another holds and for another file on 9, and the
lock still held after it; the other side's processes refused 75 (a gate run, an emulator build); a check that fails
gives 69; as root, another user's emulator refused while root's gate run holds the lock. verify.sh end to end (a copy
under a private name), its stock file a fifo that keeps it in its first leg: on its own it takes the lock, holds it
while it runs (the emulator refused 75, who naming it) and frees it when it ends; inside vm-exclusive gate it goes on
holding the lock handed down (who still vm-exclusive's); beside the emulator it refuses (75, its refusal line last,
naming the holder); with the emulator's clone in its footprint, an entry script without the line, and one with the gate
VM's commented first form left in, are refused (75, its refusal line last, the script named, no section begun).
patch_emulator.sh, the line taken from tools/vm_quiet_check.py: --check fails before; the patch puts the line second,
takes the first form out, keeps bodies and modes; --check passes after; a second patch changes nothing; a script that
lost its line, one that still carries the first form alone, and a stray earlier line, are found by --check and patched;
a missing script and one without a shebang give 66, nothing patched; usage 64; the scripts as the gate VM had them
(their first three lines as recorded there, the commented first form on line 2), as its failed patch left them (that
line on line 3), and a comment naming vm-exclusive: found by --check, and every other line naming vm-exclusive taken
out; a patcher without the check, or given a line that does not name vm-exclusive, gives 69 in both modes, nothing
changed; the line at work: the script re-runs itself holding the lock as cdj, is refused while the gate holds it (also
with VM_EXCLUSIVE_HELD=cdj alone), runs as it is inside the emulator's own lock, is refused when started inside a gate
run, and keeps its arguments across the re-run (one with a space, an empty one, a glob, an option); through a Python
launcher's subprocess, which closes descriptor 9, an entry script started by another runs as cdj, holding the lock
through the process it descends from (arguments kept), while a gate run is refused 75 naming the outer script, and ends
0 with the lock free after it; refused 75 instead: VM_EXCLUSIVE_HELD=cdj set after a Python hop inside a gate run, and
an ancestor with the lock open but not holding it while the gate holds it; through a Python hop --holds gate gives 1
under the gate's lock and under the emulator's, --holds cdj 1 when the hop drops the variable and 0 under the emulator's
lock. install.sh (as root): a fresh install (owners 0:0, modes, the copies); an earlier install moved (the folder and
the lock file the user's, who a link): the lock file kept, the link replaced, its target untouched; refused 75 while the
lock is held, nothing changed; nothing installed when the tests fail; refused when not root. Nothing left running. Not
pinned: the real paths themselves (only the gate VM has them; each copy is made by replacing them, and a script that no
longer names one fails here); the gate VM's scripts beyond their first three lines (their bodies here stand in for the
rest); as a user, install.sh and another user's emulator.

### gate_vm.installed
(l.83 until release A63)

where the gate VM's lock is installed (/usr/local/lib/mdj-vm), its copies of the check and of vm-exclusive, which the
emulator's side runs, are this tree's tools/vm_quiet_check.py and tools/gatevm/vm-exclusive.sh (after a change: sudo sh
tools/gatevm/install.sh)

### tools.zig
(l.84 until release A63)

zig 0.17.0 (clang 22.1.8): the compiler the released ARM binaries came from (the cross-build is deterministic)

### stock.unpack
(l.85 until release A63)

the stock rootfs unpacks with the kernel's own code (firmware/extract_rootfs.sh: Linux 2.6.31 unpack_to_rootfs)

### stock.busybox
(l.88 until release A63)

CK_BUSYBOX_ROOT holds the stock image's own BusyBox, kobs-ng and libraries (SAFETY G3: the box's binaries, not
stand-ins)

### tools.qemu
(l.90 until release A63)

qemu-arm-static present (the box's BusyBox, kobs-ng and our ARM builds run under it)

## 1. no-brick gates (docs/SAFETY.md)

### brick.audit
(l.93 until release A63)

brick audit (C1-C5, D1): no NAND or memory device, no flash/UBI tool, no kobs-ng/regutil, no reboot, no never-send
ioctl, no ROM-bit or fuse register and nothing of the kernel's fuse interface, no dd of= or /proc,/sys write, no global
sync (in C: called, as a function pointer or in a macro, the syscall by name or by number in any spelling, a sync
command string; none at all in the boot scripts), and in the shell scripts no function or alias named after a stock
applet, builtin or binary, no eval, trap, source or dot command, no command word, no backslash outside quotes, no dmesg
with an option, no cp, mv, ln, install or redirection into a bin directory, and no PATH but the stock one (as plainly
written: a word split by quotes, one made by a glob or an expansion, and a write into a bin directory by other means are
not seen: Addendum 58 §7 and its second review, S14 S19), in anything that runs on the unit; the logger passes its
pinned rules; the panel driver's buffer (R9, Addendum 74, SAFETY D8: the path /dev/fbuf only in its one open line, its
descriptor only on its pinned lines, every mmap anonymous or one of two pinned lines -- the panel driver's with the
literal length 0x3FC00 at offset 0 -- and only ever called, no mremap, the flip's number only in its define and its name
only there and in the pinned wrapper, makedev(252) only in the device check and a mknod of char 252 only on the
checker's pinned stock-parity line, FBIOPAN_DISPLAY only in the pinned pan line, which refuses while that buffer is
mapped, each pinned line exactly once; since test player 5 the stock kernel's wait for the panel's refresh,
FBIO_WAITFORVSYNC, measured once at the start: its number only in its pinned assert, its name only there and in the
pinned wrapper on fb0's descriptor with a pointer to 0 and only while that buffer is mapped, the wrapper called only on
the one pinned line of the measurement, at most 12 waits, the first failure ending it, and since test player 6e
(DECISIONS Q202: a refused measurement made again while no track plays) on the one pinned line of a retry's pass, at
most 3 waits, the first failure ending it; as plainly written, a number built by arithmetic, a path built at run time
from pieces that do not name it, a descriptor reached through /proc/self/fd (R7 refuses /proc paths), and a pinned line
moved into another function or called more often are not seen) and no mxs_viim (R1: by path, alias or number; since
Fable's second opinion on A59, its F1, every device number read as the code that makes the node reads it: makedev's in
any C spelling, a mknod's as the box's BusyBox reads it, b, c or u and decimal with any leading zeros)

### brick.self
(l.94 until release A63)

the brick audit catches each of its 209 planted violations by the rule it breaks (both independent reviews' sets and the
add-on block included: /sbin/reboot, kill -s TERM 1, killall init, ioctl numbers in any spelling or from argv,
lower-case registers, device names pieced together, /proc,/sys writes through a variable, a helper or a constant, the
settings UBIFS, Gemini's u and create_ubi.sh, pfiflash, pddcustomize, the kernel's fuse interface /sys/uid/otp however
spelt, a flash tool / kobs-ng / reboot in mdj_addon.sh, a pidof function or alias, a [ function, eval, trap, source, the
dot command and a PATH of their own in the boot scripts, a sync in mdj_checker.sh / checker_wrapper.sh / mdj_addon.sh,
system of sync, an execl of /bin/sync, busybox sync and sh -c sync as constants, sync through a function pointer (also
after a quote char literal) or a macro, syscall(0x24), syscall(36+0), a syscall split over two lines, a bin file moved
away, relative and mid-path dot-segment targets, a trailing /sbin/.. kept as an arg in /sbin, a bin-write built inside a
quoted string and reaching a shell by a pipe, a group, a function, an exec-redirect or a written file, and in the logger
a cpufreq write, a write through kparams.txt's loop variable and a clock register written; since Addendum 74 (145
before) R9's and R1's 30 for the panel driver's buffer and mxs_viim: its one mapping with twice the length, a length
from a variable or an offset (edited in place), a second mapping of the descriptor, the pinned mapping line repeated,
the descriptor duplicated, a shared mapping of another descriptor, the node's path from the environment (also in the
pinned line), from an option, pieced together and opened a second time, the device check loosened, the flip's name to
the keyb wrapper, on the keyb descriptor and on fb0's descriptor, its number on the keyb descriptor, in the keyb block
and in its define repointed at FB00 (R5), a pan of fb0 outside the pinned line and the pan's guard removed, another node
made for the device, its path in a boot script, an mremap, mmap behind a macro alias, and mxs_viim by path, alias and
number; since test player 5 (175 before) R9's and R5's 19 for the refresh's wait, FBIO_WAITFORVSYNC: a second call site
and a second call of the wrapper (a wait every frame), a second wrapper, the pinned wrapper and the pinned measurement
repeated, the wait on the keyb descriptor, through mdj_out_ioctl and through syscall(), its number in hex, in decimal
and in the keyb block, and edited in place its asserted number, the wait sent to the panel driver's node, the wrapper's
request made a blank, a blank added beside the wait on its line, its guard removed, its argument NULL, more than 12
waits, and going on past a failure; since Fable's second opinion on A59 (194 before, its F1 and F2) R1's and R9's 11 for
the device numbers: mxs_viim's minor in hex and with a suffix, its major in hex, the MTD char major in hex, a char node
by u and the numbers with leading zeros in a mknod (R1), a node made for the panel driver by mknod in a boot script, by
u with a leading zero in the add-on block and from a C string, and the checker's pinned stock-parity line in another
file and with more on it (R9); since test player 6e (205 before, FINDINGS Addendum 84; DECISIONS Q202) R9's 4 for a
retry's pass: the pinned pass repeated, made from the player, and edited in place more than 3 waits a pass and going on
past a failure ...), flags none of its 6 harmless boot-script lines (a bin path named in prose with no write verb or
redirect, a cp source in a bin dir, a plain dmesg piped) and passes the clean tree

### brick.reach

The brick audit reads what lies in player/src and player/onbox, and says nothing of a file that lies elsewhere: it would pass with a
file less. So firmware/audit_reach.py asks the images' own compiler which files it takes for each of the unit's five programs, with
the lines of release/build_images.sh, and each of them has to be one that the audit reads. Left out by name are four tables of
numbers of the borrowed MP3 decoder (src/mp3/*.dat), as long as a program takes them in. Release A65, FINDINGS Addendum 108 §5.4.

What it does not see: the shell scripts of the images (the audit names those itself), and a program that release/build_images.sh does
not build. One that it builds beside the five is told.

### brick.reach_self

firmware/audit_reach.py on a copy of the tree with one mistake at a time: a header in a folder beside src/, a file that is no C by its
name, a header of the tests in the LAN daemon, a folder that is a link, a brick audit that looks into a folder less, a program more
in the images' builder, and a table of numbers that no program takes in any more. Each is told, by the file's name where it is one.

### brick.flash_tools
(l.95 until release A63)

R2's list covers every flash, NAND and UBI tool the stock rootfs ships, found by name and by content (brick_audit.py
--stockroot)

### logger.rules
(l.96 until release A63)

the instrumentation rc.local (the stock one + firmware/instrument/mdj_logger.sh) passes static_rules.py: stock prefix
unchanged, no $(( )), no special-built-in redirection, stock applets only, regutil with one allowlisted literal address,
kobs-ng only dump/extract, mtd0 only read, writes only into the report folder

### logger.rules_self
(l.98 until release A63)

the static rules catch each of 37 planted mutations of the logger by the rule it breaks (arithmetic, special built-in
redirection, foreign or forbidden applets, regutil outside rr(), an rr call in regutil's two-argument write form
(refused as a form: rr() passes only the address), a register outside the allowlist and one read twice (the ninth
review's gate-3: the one regutil line, the rr form and the allowlist each have a rule id and plants of their own; not
pinned (the narrow review's boot-2): the rr form's literal 8-hex address clause, which no plant tests alone (a form rule
that takes any word, or lower-case hex, passes the selftest, the allowlist rule then catching the address), and the
name's form, a label only (a name rule that takes any word passes it too); and the allowlist compared as a list, not a
count (a count-only compare passes the selftest, and a register swapped for another is then caught only by
test_logger.sh's argument check, leg 118)), kobs-ng init (also after a log call), mtd0 writes, /dev/mem, '..' into the
settings UBIFS, cp or mkdir outside the report folder, $( ) or `...` inside a log message, eval, env, time, nice or sh
-c running another command, a sync too many, a clock register's rr call in the two-argument form and one outside the six
(HW_CLKCTRL_RESET), a write to a scheduler setting, to cpufreq and through kparams.txt's loop variable, the start-only
guard removed)

### addon.rules
(l.100 until release A63)

the v3 add-on rc.local (the stock one + firmware/addon/mdj_addon.sh) passes static_rules_addon.py: stock prefix
unchanged, no $(( )), and the block is the canonical dispatcher that only backgrounds mdj_checker.sh in add-on mode — no
NAND device, no kobs-ng/regutil, no flash tool, no kill/reboot, no register, no write anywhere but /dev/null

### addon.rules_self
(l.101 until release A63)

the add-on static rules catch each of 13 planted mutations (arithmetic, an extra command, a mount, a kobs-ng call, a
NAND write, a reboot, a regutil poke, a register constant, a settings-UBIFS write, the start-only guard removed, the
stdio detach removed, a different exec target, the block saved with CRLF line ends)

## 2. ARMv5 cross-builds (musl static; deterministic)

### onbox.build
(l.106 until release A63)

the five binaries that go into images build: mdj_player (+libmad FPM_ARM), mdj_probe, mdj_netd, mdj_input_test,
mdj_output_test

### onbox.static
(l.107 until release A63)

each is a static ARM EABI binary

### onbox.again
(l.108 until release A63)

a second build of each of the five is byte-identical (deterministic: an image's hash identifies its sources)

### ${t%_test}.build_arm
(l.110 until release A63)

tests/$t.armv5 builds (static ARM EABI)

### stream.build_arm
(l.112 until release A63)

stream_test.armv5 builds (libmad FPM_ARM)

### rq_table.build_arm
(l.113 until release A63)

rq_table_test.armv5 builds (libmad's Layer III requantization table, computed at start-up since Addendum 55)

### crc_table.build_arm
(l.114 until release A63)

crc_table_test.armv5 builds (dr_flac's and libmad's CRC tables, computed at start-up)

## 3. firmware images (firmware/)

### sb.self
(l.118 until release A63)

SB v2 unpack + repack of stock is byte-identical; an edited section round-trips; a plain-sum checksum and a stale
trailer are refused (sbv2_pack --selftest)

### image.tooling
(l.119 until release A63)

the image tooling fails closed (firmware/test_firmware.py, its 40 checks pinned): a non-stock input is refused; verify()
catches ROM-valid changes outside the initramfs and a changed header; the cpio is read the way the kernel reads it; a
build that fails verification writes nothing; the stock file is never overwritten; each builder hands the packer its
packing (DECISIONS Q90, Q240): the add-on's and the player test image's builders the add-on builder's ZOPFLI_OPTS,
zopfli's blocksplittingmax 60, the instrumentation builder the module's defaults

### image.v2
(l.120 until release A63)

the instrumentation image builds from this tree (build_instrument_fw.py: stock rc.local from the image + the logger, the
probe just built, the checker and wrapper under non-boot names)

### image.player_test
(l.122 until release A63)

the player TEST image builds and verifies (build_player_fw.py --test-only; deterministic build id): every last member ==
its source, kernel bytes outside the initramfs identical; and, since DECISIONS Q240 (FINDINGS Addendum 89), it is packed
as the add-on is (DECISIONS Q90; firmware/packing_check.py, its exit code 0 and the line PACKED AS THE ADD-ON both
required): the file the stock image's length; its initramfs gzip a whole stream, ending at its gzip trailer, and, byte
for byte, the cpio it unpacks to packed again by the installed zopfli (its version not checked here: setup.sh installs
0.4.3, and the pins of v2, above, and of the add-on, below, hold the flashed images to its bytes) with the add-on
builder's own ZOPFLI_OPTS (blocksplittingmax 60); after it zeros only, exactly to the end of the region; and the check
refuses an image it must refuse (Addendum 89 §10), the v2 image built above with zopfli's defaults: its exit code 1 and
the line NOT PACKED AS THE ADD-ON both required (the add-on's own bytes are its pin's, below)

### image.addon
(l.126 until release A63)

the ADD-ON image builds from this tree (build_addon_fw.py: stock rc.local + the add-on dispatcher, the checker, the
read-only report, the player and bring-up tools under non-boot names; cdmp_next_checker.sh left STOCK)

### report.check
(l.139 until release A63)

tools/mdj_report_check.py answers the Addendum 43 §4.3 gate on synthetic v2 reports: copy #1 recovered across a bad
block (G1 PASS), copy #1 erased (G1 FAIL), NAND_SECONDARY_BOOT set (ALERT); the fuse decode (G2): each of the 96 bits of
OCOTP ROM0-2 alone and 18 read cases give the verdict the RM allows, never a PASS on a blown, reserved or unreadable
bit; G1's one exception to equal available sizes, the first MDJ-900's factory layout (copy #1 @0x1580000, kobs-ng's
place for a 40 MiB boot area, in an mtd0 of exactly 100 MiB, 0x6400000, the unit's, and no other: Sander's decision,
2026-11-13): PASS only on exactly that layout with copy #1 valid and every other G1 rule kept, each of 56 layouts that
differ from it in one respect refused (the factory places in an mtd0 of 40, 41, 64 or 127 MiB or one block either side
of 100 MiB among them), UNKNOWN with the factory places in a 41, 64 or 127 MiB mtd0 (in a 40 MiB one they are kobs-ng's
own layout, with equal available sizes, which G1 passes without the exception), and G3's copy #1 area ending at 40 MiB
there and nowhere else; G1 never PASS on 20 kobs_dump.txt files one kobs-ng dump -v never prints, each UNKNOWN for its
reason: a firmware copy's line or a structure copy's Valid line listed twice (8, in the factory layout and in the
equal-size 50 MiB one), a copy numbered with a digit other than 0-9 (5), a structure's copies other than exactly 0 and 1
(4, among them copy numbers 10 and 01), structure copies with both a Valid and a 'not found' line (2: LDLB1, and NCB0
with DBBT0), firmware lines for copies #2, #12, #01 and #00 (1: copy numbers compared as written); on the 12 in the
factory layout the layout line never says 'exactly the factory layout G1 accepts', while on the 3 factory-layout dumps
with a kobs-ng warning that two copies differ, dumps kobs-ng can print, it still does; G1 UNKNOWN, never PASS, on 3
dumps with copy #1 valid that list no firmware line for copy #0, for copy #1 or for either (kobs-ng prints those two
lines last, so a dump cut short lacks one or both, and without them the copies' extents can't be checked); and, as
information only, never a gate item or a verdict, the CPU, AHB and EMI clocks from the six CLKCTRL registers: the RM's
six operating states at its own MHz, a bypassed clock divided by its own DIV_XTAL, HBUS's fractional mode, 29 divider,
gate, PLL and mode edge cases each a value or its reason, a register absent or in 7 damaged forms, kparams.txt as
written (no line names cpuinfo_cur_freq or dirty_writeback_centisecs, which the logger no longer reads: Sander's
decisions of 2026-11-13) and with 18 changes (high-resolution timers active only with every .resolution 1 nsecs and
every event_handler hrtimer_interrupt, not active only with neither in any line, unclear with either list mixed, neither
its first nor its last line deciding, or with hrtimer_interrupt and ticks only, unreadable with a timer line in another
form), one 'not in this report' line on a report with neither, and every other line and verdict of a report the same
with them and without; the test's count, 123 checks, pinned here, and each list of cases one of its checks runs pinned
by its length (the 96 bits, 18 read cases and 12 regs.txt texts, the 56 refused and 2 accepted layouts, the 3 dumps with
a kobs-ng warning, the 8 and 12 dumps with 5 and 7 in the factory layout, the 6 operating points from the PLL, 29 edge
cases, 4 registers left out, 7 damaged forms and 18 kparams.txt changes); not pinned (the ninth review's fix round's
check and the narrow review's gate-5): which cases and which expected lines each check holds (a case replaced by
another, or an expected line dropped inside a check, keeps every count)

### image.player_packing

The player TEST image is packed as the add-on is, every file the same (DECISIONS Q90, Q240): firmware/packing_check.py
packs its files again and compares. Until release A63 a part of image.player_test, whose text has more.

### image.v2_packing

The instrumentation image, which is packed otherwise, is told from it by the same program with exit code 1: so
image.player_packing cannot pass by a checker that says yes to everything. Until release A63 a part of
image.player_test.

### image.v2_pinned
(l.121 until release A63)

... and is BYTE-IDENTICAL to the released mdj_instrument_v2.gci (sha256 e4af1e2f..., docs/RELEASES.md: the image cleared
to flash; Addendum 58's build, with the logger and the probe the first unit's report asked for, its on-box dry run
validating the add-on/player checker)

### image.player_refuses
(l.124 until release A63)

the player builder refuses to run without --test-only and refuses an output name the unit's updater would list (a
boot-owning player image stays NEVER FLASH: docs/RELEASES.md)

### image.no_overwrite
(l.125 until release A63)

both builders refuse to write over the stock file, and the instrument builder refuses an updater name too (rename the
copy on the stick)

### image.addon_pinned
(l.128 until release A63)

... and is BYTE-IDENTICAL to the recorded mdj_addon.gci (its sha256 stands in docs/RELEASES.md): the build is
reproducible from this tree

### image.addon_refuses
(l.129 until release A63)

the add-on builder refuses to write over the stock file and refuses an updater name (rename the copy on the stick)

### image.own_members
(l.133 until release A63)

compared with stock, each image changes exactly its own members and removes nothing (SAFETY A5: kernel, inittab, rcS,
cdmp_next, BusyBox, kobs-ng, the driver untouched; the add-on leaves cdmp_next_checker.sh STOCK too)

### image.fresh_members
(l.134 until release A63)

the members the kernel will leave are this tree's sources and fresh builds (reviewer finding A1)

### image.rom_rules
(l.135 until release A63)

every image satisfies every boot-ROM rule (sbv2_pack --check: header SHA-1, zero-key DEK, 0x5a-seeded command checksums,
LOAD CRCs, file SHA-1 trailer, size)

### image.independent
(l.136 until release A63)

independent verification (firmware/imgverify, vendored, offline): Rockbox sbtoelf (two revisions) accepts every stream
with the zero key; an independent tomcrypt decrypt agrees; the byte diff vs stock is confined to the initramfs; the
Linux 2.6.31 kernel's OWN unpack_to_rootfs() unpacks each initramfs cleanly, last member wins

### image.updater
(l.137 until release A63)

the unit's OWN updater accepts every image: the stock kobs-ng imgverify under qemu-arm (firmware/kobs_imgverify.sh), and
refuses a copy with a damaged trailer and one with a damaged header

## 4. the instrumentation logger, as the box runs it (firmware/instrument/test_logger.sh)

### logger.members
(l.143 until release A63)

the members are taken out of the built image (what ships is what is tested)

### logger.box
(l.144 until release A63)

51 checks: the stock rootfs in a chroot, the box's BusyBox ash via qemu/binfmt, rc.local start as rcS calls it, each run
in its own PID and mount namespace; no write anywhere without a stick listed in /proc/mounts as /dev/sd* rw with
MDJ_DEBUG (the v1 trap: /tmp/0 and /tmp/1 as RAM dirs); the full report with exact kobs-ng/regutil argv (the six CLKCTRL
clock registers included, each line of regs.txt named with its own address), kparams.txt line for line (cpufreq,
write-back and scheduler settings, 'missing' for the four the stock kernel lacks, only timer_list's .resolution and
event_handler lines; nothing under /proc and /sys written but drop_caches), a real /proc/sys value recorded whole (this
machine's own dirty_expire_centisecs bound read-only over the fake one: a byte-at-a-time read gets only its first digit)
and the unit's 100 MiB mtd0 read byte for byte, report.txt and DONE.txt opening with the logger's stamp 'mdj_instrument
v2 (FINDINGS Addendum 58)', the probe's malloc_2mb line OK and no note after it; next boot, pulled and swapped sticks,
the stock updater running, low RAM (a 50 MiB mtd0 still read), an mtd0 one erase block under 128 MiB read, one of 128
MiB and one of 256 MiB refused, a small stick, shutdown

### addon.members
(l.145 until release A63)

the add-on members are taken out of the built image (what ships is what is tested)

### addon.box
(l.146 until release A63)

the add-on dispatcher, as the box runs it (firmware/addon/test_addon.sh): static rules + selftest, the block parses
under the box ash, rc.local start returns at once having backgrounded /usr/bin/mdj_checker.sh exactly once with
MDJ_FROM_RCLOCAL=1, cwd /, stdio detached; rc.local stop launches nothing

## 5. player: host builds + tests (player/)

### deck.build
(l.151 until release A63)

deck_test builds

### deck.no_export

deck_test as anybody can run it: without the owner's analysis file it skips the few lines that read one and tests the rest.
Until release A65 the gate ran the deck's main test with that file alone, so check.sh had to leave it out, the test that
somebody who changes the deck wants first. With the file: `deck.host`.

### deck.host
(l.152 until release A63)

deck_test: all checks pass

### deck.tempo_rates
(l.154 until release A63)

deck_test [19] (Addendum 54): MASTER TEMPO and KEY SHIFT keep the tempo with 48, 88.2, 96 and 192 kHz sources in
256-frame periods (the A53 deck played them up to 2.07x fast) with the stretcher really in (the 220 Hz tone at 220 Hz,
at 164.8 with the key shift), the stretcher is the 44.1 kHz one (since test player 5, FINDINGS Addendum 76 §1,
SoundTouch's TDStretch: its rate 44100, a 256-frame overlap, 11330 frames of input, 73 KB; the WSOLA's was 689 KB, not
up to 3 MB; the source used per second since then the least-squares slope through the clock read a period apart, as
TDStretch renders a sequence's input at a time), and at 96 kHz the heard position stays within 12 ms of the sound (A53:
~70 ms)

### deck.slip_returns
(l.155 until release A63)

deck_test [20] (Addendum 54 reviews): every way into a slip — a loop, a hot cue held, a scratch grab, SLIP PAUSE, slip
reverse — returns where the deck played straight through is heard, at 44.1, 48, 96 and 192 kHz: within 1 ms on the plain
path (the slip shadow ignored the source/output ratio: -162 ms at 48 kHz, -1.08 s at 96), within 12 ms with MASTER TEMPO
(the return skipped the stretcher's look-ahead: +27 to +61 ms); read back from the audio

### deck.stretcher_out
(l.156 until release A63)

deck_test [21] (test player 4, FINDINGS Addendum 75, the DJ review's PLATTER-6): playback leaving the keylock's
stretcher while it plays — a platter grab (VINYL) with MASTER TEMPO or a key shift on, KEYLOCK off with no key shift,
the key shift back to 0, KEYLOCK off under a key shift (the stretcher restarted) — goes on from the frame being heard,
read back from the audio (a ramp naming its frames) within 2 frames of the next one, the grab holding that frame (the
third test player's deck skipped the look-ahead, 27-39 ms here; landing by the nominal lag instead of the last pull's
read position missed by 0.5-5 ms); in a loop, just after the clock wrapped and before the ear did, the landing stays in
the loop on the frame heard next (since test player 5, FINDINGS Addendum 76 §1, the loop 136 ms, longer than
SoundTouch's look-ahead of up to ~95 ms, and "just after" its first half; and a new check, a 34 ms loop with more than
two laps rendered past the ear (deck_test.c's; until Build C this text said a 68 ms loop and a lap): the landing folds
back by every lap, onto the frame heard next — 10 checks, 9 before); since release A65 the clock in a loop's pass
already and the ear still in the music before that loop, or in the longer pass of a loop just halved: each frame follows
the last heard, into the loop and on round it (13 checks); paused, KEYLOCK off moves nothing; since test player 5.1
(FINDINGS Addendum 77 §12, DECISIONS Q140) the stretcher of a deck paused 1 s stands, PLAY is heard at once from the
frame it started from, and KEYLOCK off a period later goes on from the frame heard next (until then: PLAY began with the
stretcher's silence, and the landing went back to the frame PLAY started from); PLAY before the tail has played out, the
stretcher's silence behind it: KEYLOCK off while that silence is heard gives back only what the running clock rendered,
not the silence — back on the frame PLAY started from (11 checks, 10 before)

### source.self

What asks the player's source for words must read it as the compiler does. tests/csrc.py reads the odd pieces of C in
tests/testdata/odd_c.txt right, or refuses them: a brace in a string, a macro over several lines, an #if with a brace in
each branch, a function's name in another's body, an else that belongs to the outer if. Every file of the player reads
the same with other blanks, line ends and comments between its words. The player written down as csrc.py shows it is the
same program behind the preprocessor, word for word. And a name is found in every file of src/, also in one that is no C
by its name.

Every fact of tests/testdata/source_words.txt holds, and none can break unseen: each statement of it gone, changed or
with another in front of it; the same once more, in another function, under an `if`, or behind what it stands before;
the words of a count once more, in the borrowed code too, and once less; a name that is forbidden called otherwise, so
that nothing is forbidden any more; a second function of the same name, which would answer for the first; and the
mistakes that stand beside the facts in the list ("caught in …"), each of which once slipped past a fact or could. For
source.deck_past_lock the lock is let go behind each place where the player gives the deck a name, and in twelve odd
ways, of which only the wrong uses may be told. The number of facts is pinned here and in each check that asks for them,
so none goes without a change of this script.

What it does not see: whether the words do what they should. So a check of the source is the last resort (AGENTS.md).
FINDINGS Addendum 108 §3.

### source.thread_starts
(l.157 until release A63)

every thread of the player starts through mdj_thread_start, with an explicit stack of 256 KiB: musl's own in zig's
binaries is 8 MiB (zig writes a 16 MiB PT_GNU_STACK), and the device's mlockall would pin it whole (FINDINGS Addendum
54). pthread_create stands at one place in all of src/, the borrowed code read too, behind the size of the stack. The
starts are counted and each is named: the decoder, the audio thread, the 1 ms reader of /dev/keyb, the LINK file service
and Pro DJ Link's beat thread; and through mdj_job.h's one start, which names the thread after the job's function as the
stack checks read it, the loader of a track, the LINK library job (DECISIONS Q290) and, since release A65, the save of
what goes to the stick (FINDINGS Addendum 111). So a start that is added anywhere
fails this, also by the header's own macro (MDJ_THREAD_CREATE) and in a file that is no C by its name. It does not see
one behind a macro of another name.

### clang.deck_lock

Only with the deck lock held is the deck's pointer (dk.deck) read, written or handed on, and the deck behind it touched.
The marks of src/common/mdj_marks.h say of each function whether it is called with the lock or takes it, and clang's
-Wthread-safety follows every path of the player, run by a test or not. So these are findings: a function that touches
the deck without a mark, also through a name it gave the pointer or by handing it to one of the deck's functions; a call
without the lock; a call of a function that takes the lock while it is held; and a way out that leaves it held. With
lock and unlock taken away together, every one of the player's stretches that touches the deck is found.

One question is free of it: the main loop asks without the lock whether there is a deck (app_has_deck). It may, because
only the main loop puts a deck there or takes it away; reach.threads holds that no other thread leads to the question or
to who sets the pointer. The functions whose own bodies are not judged stand on a list with their reasons, whose size is
pinned. The marks are nothing to a build: the ARMv5 player is byte for byte the one without them.

Nothing gets out of the rule unseen. The player is read as the preprocessor hands it on, with the marks as it is judged
and without them as the unit's program is built: both must hold the same code. A function that a mark takes out of the
rule is found wherever the mark stands and whatever it is called, and so are the compiler's own words for it, a function
that says of itself that it has the lock, a pragma that switches a warning off and a file that calls itself the
system's.

What it does not see: a copy of the pointer that is made under the lock and used after it was let go
(source.deck_past_lock has it since release A65); whether a mark is true where a function is called through a pointer
(app_rd_dev_step, called by the reader's loop, which tries the lock itself, and the simulator's events, from their
table); a deck reached by reckoning with addresses; and every other word of the player's state that the lock guards.
tests/clang_check.py; FINDINGS Addendum 101.

### clang.audio_thread

The audio thread and all it calls allocate nothing, print nothing and ask the system only for the calls that
tests/marks_calls.h lists; the render takes no lock either (SAFETY D5: zig's malloc spins on its lock, which a thread
below this one could hold until the kernel's throttle lets it run; the stdio lock is as bad). clang's -Wfunction-effects
follows every call. Six places it cannot follow to their end, a pointer or a branch for another thread, are judged each
by itself and stand with their reasons on the list of tests/clang_check.py; one that is gone from the source is a
finding too. As for the deck lock the unit's program must hold the same code as is judged here, and a function of the C
library cannot be called fit for this thread anywhere but in that list.

What it does not see: strdup, which clang takes for harmless (reach.threads has it); what a listed system call does in
the kernel; and the 1 ms reader, whose keys' actions serve the main loop as well (reach.threads and rdmain.host have
it). FINDINGS Addendum 101.

### clang.warnings

The player is compiled for the unit's processor with clang's plain warnings and those for a value cut short: -Wall,
-Wextra, -Wshadow, -Wimplicit-int-conversion, which has -Wshorten-64-to-32 in it, and a dozen more, listed in
tests/clang_check.py. clang looks for code that is never reached in a main file alone, and the player is made of
included ones, so it is judged for that once more in one piece. The accepted findings stand on a list, each group with
its reason and its count; a new one, and one fewer, is a failure, and the list's size is pinned. No build of the player
asked for a warning before (the quality review of the player, its finding 5). gcc's warnings about the one-line style
come with the new layout.

### clang.self

Mistakes are planted in a copy of the source, and each must be found in the words of the rule that it breaks: a finding
of another kind does not count. Twenty are of the deck lock's: a function without a mark, the deck handed on, kept in a
name or taken away without the lock, a call without it, a way out with it, a call that takes it twice, the LEDs' and the
audio thread's stretch with lock and unlock gone, and eleven ways out of the rule: a mark before a function, in the
middle of its line, on a declaration alone, by another name, one more in mdj_marks.h, the compiler's own word, a
function that says it has the lock, code that is left out where the marks are on or is there only where they are, a
pragma, a file that calls itself the system's. Six are of the audio thread's: a malloc, a print and a lock in functions
that the render calls, a system call that is not listed, a malloc that is left out where the marks are on, and a
function of the C library that calls itself fit for the thread. And there is one for each flag of the warnings. With any
one of the flags, or either half of the mark behind the deck's pointer, switched off, it fails (the review of release
A64's gate, its finding 2: until then any finding counted, and it passed with fifteen warnings switched off). With other
blanks in the marks, as a formatter may write them, nothing is found.

Each judged file also holds one mistake of its own, so a compiler that judged nothing cannot pass.

### reach.threads

gcc writes down who calls whom (-fcallgraph-info). Every function outside the player that a path from the audio thread
or from the 1 ms reader leads to must stand on tests/reach_check.py's two lists, with what it does and why it may;
malloc and free are on neither. A new one is a finding, one no longer reached too. The reader's paths go through each of
its keys and what that does (act_deck_key). The functions of the player that print on such a path are named as well.

So is each part of the player's state (app_t) that one of the two threads names on its way, with why it may. The
settings are not on the reader's list: the main loop writes them without the deck lock, and the reader has a copy of
the two that its keys need. The audio thread may read four, each by its name. What is handed on as a pointer counts
where the state is named, whichever pointer to the state it is named by.

The reader runs at SCHED_FIFO just below the audio thread. An allocator's lock that spins, or the stdio lock held by a
lower thread, would hold it, and the deck lock with it; and a wait for the deck lock would lend its priority to whoever
holds it (DECISIONS Q157; SAFETY D5).

And of the player's threads and jobs, found by their starts, none may lead to what the main loop has for itself: the
question whether there is a deck, asked without the lock, and the functions that put a deck there or take it away
(clang.deck_lock). Both are read behind the preprocessor and statement by statement (tests/csrc.py), so that neither a
macro nor a layout hides one; whoever hands on the pointer's address counts as well. The main loop's own three are
pinned by their names.

A save's job works on a copy while the main loop goes on with the player (src/dj/app_save.h). So it has a list as well:
the seven parts of the player's state that it may name. All else of a save is the main loop's.

What it does not see: a call through a pointer (the functions that make one are listed, and what they are given are
roots of their own); and the two things of source.reader_rules. rdmain.host [8] holds which keys are the reader's, and
counts the allocator's and the prints' calls of each as it runs. The sizes of the lists are pinned. FINDINGS Addendum
101.

### reach.self

A malloc in a function that the render calls, a print on the audio thread; a malloc, a copied name, a message on the
screen and a line of the log in what the reader's keys do, a line in its loop and at its start, a file opened in its
wait, a new callback of its; a setting read there past the reader's copy, in what a key does, through a pointer to all
the settings and through a global one, and a fifth setting read by the audio thread; the track loader's thread asking
for the deck and the LINK job taking it away, by a function of the main loop's, by itself with blanks in the words,
through a macro and through the struct the pointer is in; a save's job that takes the deck away, reads a setting past its
copy, or puts a message on the screen itself: each planted in a copy of the source and found with the way that leads to
it.

### source.format

One step a line, two blanks for each level, at most 120 characters, so that a stranger can read the source and a change shows as
the lines that it changes (AGENTS.md, the first of its principles for the code). `.clang-format` says how, `tools/format.sh` does
it, and this check asks clang-format 22.1.8 whether every file is so. It is pinned (`setup.sh` fetches it by its sha256), for
another version breaks some lines at other places.

It asks for all the C under player/ and tools/, whatever folder it lies in. Its last line says how much is left as it was
written, and the check pins that: the files of `.clang-format-ignore` (what is generated or borrowed, and what the cleared
images hold), and the lines from a `// clang-format off: why` to its `// clang-format on`, or to the file's end where there is
none; most of them are lines that `firmware/brick_audit.py` compares with its own, letter by letter.

With the layout the compiler's warning about misleading indentation is worth having: since release A65 no build of the tests
switches it off, so a line that is set in as if an `if` held it is an error in all that are built with -Werror.

What it does not see: whether a step is short or a name is good. It asks nothing about the words of the source; no check that
reads those sees the layout. FINDINGS Addendum 108 §4.

### format.self

tools/format.sh on a small tree: a file that is laid out passes; two steps on a line, a comment wider than a line and a file in
a new folder are told by file and line; what is left alone stays as it is, by its name too; the lines that keep a layout of
their own are counted, also where the word is the formatter's other one and nothing ends them; what it lays out is as the good
file is. And nothing passes that could not be asked: not with settings that clang-format cannot read, not without them, and not
with another version, nor with one whose number only begins like the right one.

### source.principles

Three principles of AGENTS.md (DECISIONS W66) that a count over the player's code can hold, each with a number for each
file that may only fall: no new `long`, signed or not, for a size or a place (it has 32 bits on the unit, and a load
that never ended came from one); the clock read in mdj_now.h alone; and a word that threads share read and written
with MDJ_LOAD and MDJ_STORE, the ordered accesses and exchanges only where they are now. A number that is too high is a
failure as one that is too low: so it is brought down when a use goes. The three sums are pinned in the check. Its
selftest plants one more of each, and takes one away.

It reads the source as text, the last resort: no test and no warning sees these. tests/principles_check.py; FINDINGS
Addendum 101.

### thread_stack.host

A thread started with mdj_thread_start, and one of a job's, asks for the size of its own stack: 256 KiB, as mdj_thread.h
says, and not the library's 8 MiB, because every page of it is locked in RAM on the unit (SAFETY D4).
source.thread_starts reads the lines that set it and passes when a second, larger size is set after them or when the
attributes are not passed on; this test fails on both (the review of release A63's fix round, its note 6).

### scratch.build
(l.159 until release A63)

scratch_test builds (Addendum 52: a quantized platter encoder at 500 Hz polls and 256-frame blocks)

### scratch.host
(l.160 until release A63)

scratch_test: position tracking never jitters more than the velocity model and never drifts (256..4096 ticks/rev),
follows a 3 Hz baby scratch within 25 ms, keeps the slow-drag jitter under 5 % at 2048 ticks/rev; both models stop dead
/ rewind / resume

### sync.host
(l.162 until release A63)

sync_test (Addenda 53, 55): simulated players exchanging encoded Pro DJ Link status and beat packets and the takeover
requests — SYNC with no master asks a player to become master (sync control 01) and asks for the skip onto its beat, at
its tempo and with no bend (release A65, DECISIONS Q309; the skip itself is the app's: syncdeck), the tempo takeover
after SYNC off, MASTER by request (the yield, Mh, Sync_n one more), the unsolicited handoff when the master's track
ends, a silent master kept 8 s and then replaced (a master that stalls 3.5 s in a track load is no takeover), a master
followed to just under +100 % of the deck's tempo, and from there on a deck that stands at the bound (a master at 174 on
tracks of 88, 87 and 86; the slow bound the same), two MASTER presses at once
(the lower number keeps it), two masters after a silence (the playing deck keeps it; both playing, the lower number, and
the other turns SYNC off at its tempo instead of jumping: Addendum 55 review finding 2), 15 devices against a table of
12 (the master and the deck we follow never dropped: finding 3), MASTER with no player number refused, SYNC never
deadening the fader, the handover keeping the matched tempo, two and three decks asking each other ending with one
master, a deck losing master following it with SYNC on and staying free with SYNC off, an unanswered request dropped
after 2 s, a DJM as master, a DJM's sync controls. Since release A65 (FINDINGS Addendum 107) also the slide: the
master's beat jumps by 0.1 to 0.5 beat, and our deck is in after 2.0 s by an even bend, from the second packet on; none
for a packet 60 ms late, for one wrong look at our own beat or for another player's jump; the same slide where the deck
we follow gives MASTER to a third, and the skip for a deck that gives it up itself; SYNC pressed just after such a jump,
before two packets have told of it: the skip once more; a deck off the beat by the DJ's own timing, which keeps its
offset; a deck in a loop, left alone until the loop is left; a track without beats, on its fader; a CDJ that plays while
its beat cannot be followed (its PLAY flag off, its play state 3 or 4); and the beat packet with tempo 0 that a CDJ
sends when PAUSE is pressed just on a beat. And two devices with one number, at the rule's very bounds (Addendum 108 §15)

### link.host
(l.163 until release A63)

link_test (Addenda 53, 55) on loopback: the 72-byte beacon round trip (version 2: the Pro DJ Link player number, the
stick served, the key; version 1 refused, odd values tamed), beacons between two sockets, a ping of A63's answered and none sent, the peer table
forgetting an MDJ silent for 10 s, the file service read/seek/reconnect through a FILE* (1 MB byte for byte), '..',
absolute, symlink-out, missing and directory paths refused, the stick root (MDJ_NET: the LAN shell's token) and MDJ/
refused and a link to MDJ_NET inside Contents/ refused (review finding 1), PIONEER/ and a lower-case contents/ served,
STAT, fetch, the /@link/ hook, no stick -> refused, the reconnect backoff (review finding 5a)

### link.peer_tool
(l.164 until release A63)

tools/mdj_link_peer.py (Addenda 53, 55: a laptop on the LINK cable plays the other MDJ): its codec decodes the C
encoder's version-2 beacon field for field and re-encodes it; its file client reads link_test's file service byte for
byte (1 MB) and is refused a path out of the root

### sync_link.asan
(l.165 until release A63)

sync_test and link_test under ASan+UBSan (the beacon codec, the file server thread, the FILE* cookie; leaks checked)

### prolink.host
(l.166 until release A63)

prolink_test (Addendum 55) under ASan+UBSan: the Pro DJ Link packets field by field (announce, the three claims,
keep-alive, conflict, assignment finished, a mixer's number request, beat, takeover request and response, sync control,
on air, the CDJ-2000nexus status), decode(encode) for every kind, every truncation of every packet and 20000 random
datagrams read nothing past them, the number claim on a simulated network: alone (3 + 3 + 3 + 3 packets 300 ms apart,
then keep-alives), the setting's number, conflicts both ways, a settled player cutting a claim short, a mixer assigning,
a full network, two of ours at once; a CDJ's keep-alive for the number we are claiming, heard after our pick, taken as a
conflict; a CDJ that keeps our number alive and ignores our conflict wins it at its second keep-alive; two of ours on
one number: the higher IP yields (Addendum 55 review finding 6); our own packets from another of our addresses, or
carrying our MAC, never a device, a claim or a conflict (FINDINGS Addendum 60: our keep-alive from our link-local
address was a device holding our number, given up at once; a claim of ours from the box's other address or from the
address before a change, read after it, made us give our number up)

### prolink.peer_tool
(l.167 until release A63)

tools/mdj_prolink_peer.py (Addendum 55: a laptop plays a CDJ): its codec decodes the C encoder's status and beat packets
field for field

### plnet.host
(l.168 until release A63)

CHANGED ON PURPOSE by test player 6l, for a review of its own (FINDINGS Addendum 100 §5): the beat thread asks for
SCHED_FIFO 45, and the check that it is an ordinary thread wants that now where this run may have it (root), and its
answer kept where not; plus [4] granted, refused, and not asked for with coarse timers, and [5] no allocator call, no
stdio and no lock on it from then on. plnet_test (Addendum 55) on loopback under ASan+UBSan: the three Pro DJ Link
sockets, no port sharing (a second program on our ports is refused: it would take our unicast), the kernel's receive
time and not the read's; the beat thread: beats leave at their posted time (median within 1 ms), a replacement due
earlier is not held back, a cancel never leaves, a beat 30 ms late is dropped and one 5 ms late goes at once, the
coarse-timer path (sleep to a tick before, then the clock), 2000 posts in a burst then one; close joins the thread and
closes everything; the thread's statistics of why a beat is late (FINDINGS Addendum 60): every beat sent in the lateness
histogram, a beat seen only past its time counted so and not as a wait, the waits and the clock read in a loop on the
coarse-timer path, its scheduling as the kernel reports it for that thread (a nice value set on its id from outside read
back).

How far from its time a beat left is the thread's own doing: what the kernel says that it kept the thread waiting for
a processor, from right before the beat's time, is taken off. A beat that the thread has dropped is asked for again
where the machine was the reason, and only there. So a busy machine does not fail it, and a thread that drops beats or
comes late by itself does. The last lines say how many beats were thrown away and asked for again, and why: they explain
a check that had 0 beats (tests/beat_thread.h, FINDINGS Addendum 108 §12)

### plnet.granted

... and this kernel granted the beat thread SCHED_FIFO 45 in that run: the priority SAFETY D5 speaks of, on the thread
itself (the review of test player 6l, its L4)

A second verdict on plnet.host's line until the gate had its new form. One function, beat_priority, reads what the
kernel reports for the thread out of plnet_test's words, for this check and for threads.one_cpu. Where this kernel
refuses the priority to the run, both are refused by name: a failure in a release run.

### beatclaim.host
(l.169 until release A63)

beatclaim_test (Addendum 58 review F17) on loopback under ASan+UBSan: a beat the beat thread has taken is never counted
as superseded, nor sent twice (src/dj/mdj_plnet.h's claim word: each post swaps it, the thread takes a post by a
compare-and-swap just before it sends): a beat that went out says so to the cancel after it, one cancelled in time never
leaves, 300 cancels that come as the thread takes the beat (each beat arrived exactly when its cancel said it was taken,
and both happen), a beat posted again as the player posts it — a cancel first, the copy only if the beat had not gone
(the copy first, then a cancel, let one due at once leave twice: the check of the review's fixes) — arrives once either
way. No limit in it is a time: it waits until the thread has counted the beat, so a busy machine does not fail it
(FINDINGS Addendum 108 §12)

Such a race comes as it likes: a thread that sends whatever its claim says showed in one run of thirty. So it is run
on purpose too. The thread reads the clock between its last look at the mailbox and its claim, and again between its
claim and the send; the clock is the test's there, and the cancel comes with that very reading. And two threads fight
for the claim word alone, up to 300,000 times, one taking and the other cancelling in the same moment. A claim or a
cancel that looks first and writes then is found by that, but only where two processors are free: on one, or on a
machine that is full, the two threads do not meet

### beatwait.host
(l.170 until release A63)

the Pro DJ Link beat thread sleeps between beats whatever its wait returns (test player 4, FINDINGS Addendum 75;
tests/beatwait_test.c on loopback): its ppoll fails at once with ENOSYS, as the box's 2.6.31 ARM kernel's does (its
syscall 336 is sys_ni_syscall: the third test player's thread never slept, ~60 % of the unit's CPU, the decoder starved
and the sound stuttered), and the thread, which waits in select, takes no CPU idle for 300 ms, never calls ppoll, sends
10 beats on time and counts its waits by why they ended (by a post, at their time); then its own wait made to fail at
once (ENOSYS, EINTR, EBADF) or to return 0 at once: about one look a millisecond, under a quarter of a core, beats still
on time, each end counted (failed, with its error; early); the real wait again; close joins at once; since test player
6l (FINDINGS Addendum 100 §5) all of it at SCHED_FIFO 45 where this run may have that, and [8] a nap that does not sleep
either: the thread is an ordinary one again within 0.3 s of its own processor time. The beats' times are the thread's own,
as in plnet.host

### beatwait.asan
(l.171 until release A63)

beatwait_test under ASan+UBSan (test player 4, FINDINGS Addendum 75): the same checks

### decprio.host
(l.172 until release A63)

the decoder thread's priority (test player 4, FINDINGS Addendum 75; when it hurries: DECISIONS Q217, Q221, FINDINGS
Addendum 86; tests/decprio_test.c, src/dj/mdj_decprio.h): nice -5 while it must hurry, else nice 10. [1] It hurries
while a re-centre is pending, while the playhead stands outside what is decoded, and while less than 1 s is ahead (0.9
s, not 1.1 s; once it hurries, until 1.5 s are) where the track goes on; nothing behind makes it hurry, nor the track's
end decoded or parked there. [2] One setpriority a change, through a far jump's refill: -5 at the re-centre, 10 at 1.5 s
ahead, none while the side behind fills, -5 again under 1 s ahead. [3] is decprio.shares. [4] The main loop's kick (test player 6f's check, M1: FINDINGS Addendum 85 §11): no decoder thread (its id 0)
nothing; a re-centre pending, the playhead at or past the window's top short of the track's end, or less than 1 s ahead,
the decoder at nice 10: one setpriority -5 on its thread at once, once until the decoder has judged, none while it is
urgent or parked at the track's end; the decoder's next judgement takes over (urgent: its own -5, one stretch counted;
not urgent: the kick undone, nice 10), and a kick at 0.9 s holds it to 1.5 s; the record's flag at the urgent level
while a kick is unjudged; a kick tried from within the decoder's lowering call declines (urgent still 1), so it cannot
land before the lowering and be lost, and a kick is counted only after its own call, so a judgement just before that
call lands leaves it for the next to undo. [5] While the deck's transport plays backwards (REV, SEARCH back: the
struct's back, the main loop's) it hurries under 7 s behind too (6.9 s, not 7.1 s; 0.1 s; a full window; not at the
track's start or end); on a grid of windows its answer without, or under 7 s behind inside the window where more lies
behind; the switching (REV pressed -5, refilled to 7 s 10, under 7 s again -5, REV off 10 at once); the kick not for
that reason. Its 29 checks are pinned here and in its ASan, 32-bit and ARMv5 legs, as the other tests' legs pin theirs
(55 until release A65, when the player's three older rules and their switch went: DECISIONS Q308)

### decprio.shares

[3] of tests/decprio_test.c by itself (FINDINGS Addenda 75 and 108 §12): what the two levels give on this machine's
scheduler. On one CPU the decoder has at least 45 % of the time that it and one busy ordinary thread get together, and
30 % beside four (the weights: 75 and 43 %; an MP3 needs up to 15 %); at the background level under 15 % (10 %, the long
fill yielding to the screen; the third test player's decoder had 6 %). By the threads' own CPU clocks, so that it does not
matter what else this machine does; by the plain program and by the one under ASan+UBSan. The levels stand ten nice
values apart, and a thread may not lower its own without root: a run that began above 9 has no room for them. It says
how to start one that has, and a release run fails

### decprio.shares_x32

decprio.shares by the 32-bit binary of transport.x32

### decprio.shares_arm

decprio.shares by the ARMv5 binary of transport.arm, under qemu-arm (its threads are the host's, and so is the scheduler)

### decprio.asan
(l.173 until release A63)

decprio_test under ASan+UBSan (test player 4, FINDINGS Addendum 75): the same checks, as many

### rotary.host
(l.174 until release A63)

the BROWSE knob's false counts dropped (test player 4, FINDINGS Addendum 75; tests/rotary_test.c, src/common/mdj_rotary.h): on
a synthetic knob modelled on the MDJ-900's (bursts of 3-6 counts the other way, 16 us to 20.4 ms after a true count)
read at the main loop's cadences (every 3.3 ms, every 2.5-10 ms, 2.5 ms with a 10 ms pass every 16th): three slow clicks
with a burst after the third move the list exactly their 4; 40 fast turns each never move it the other way and keep at
least 80 % of their counts; a clean turn and single clicks either way are exact; a turn round 150 ms after the last
count is followed both ways, exactly

### rotary.asan
(l.175 until release A63)

rotary_test under ASan+UBSan (test player 4, FINDINGS Addendum 75): the same checks

### transport.host
(l.176 until release A63)

CUE held then PLAY, and SLIP from a paused deck, in the deck (test player 4, FINDINGS Addendum 75, the DJ review's
TRANSPORT-1, TRANSPORT-5 and M3; tests/transport_test.c [1], [2]; its [3] and [4] have legs of their own below): PLAY
while CUE is held plays on from the preview and the CUE release no longer returns (the review's 11 checks: a held CUE
alone still returns, a back cue, two PLAYs, SLIP PAUSE); with SLIP on a paused deck LOOP IN/OUT, AUTO LOOP, RELOOP, REV
and a hand on the platter act as with SLIP off, while the button of a hot cue is PLAY for the track as well (release
A65, as on a CDJ: Addendum 107 §3d) — no shadow running through the pause, no jump by the paused time when they end
(since test player 5 a loop or REV set so slips from the PLAY on, FINDINGS Addendum 76 §3, DECISIONS Q121: [2]'s REV off
after a beat back lands at beat 9.25, where the track would have been since the PLAY, 7.25 before; [6] has its leg
below) — while from a running clock and in SLIP PAUSE each slips as before; and [5] to [14] (some of them have legs
below): the whole file's checks. [13], release A65: SEARCH back, REV and a hand onto the track's very start, from 1,200
places each: the deck is in the track after every block, held there it is silent, and AUTO LOOP as it arrives gives a
loop from frame 1, which turns round there backwards too. [14], release A65, measured on a CDJ-2000NXS2: what ends a
slip: CUE and TRACK SEARCH back do, SLIP PAUSE too, and the next start opens a new line; LOOP IN in a loop does nothing,
nor does LOOP OUT for a loop that begins far ahead; a hot cue held to the track's end gives way to the track there, also
in SLIP PAUSE; so does the record under a hand that pushes it on to there

### transport.asan
(l.177 until release A63)

transport_test under ASan+UBSan with leak checks (test player 4, FINDINGS Addendum 75): the same checks, every deck
freed

### transport.autoloop
(l.178 until release A63)

AUTO LOOP stays in phase with QUANTIZE (test player 4, FINDINGS Addendum 75, the DJ review's TRANSPORT-3 and its check's
M2; tests/transport_test.c [3], 19 checks): pressed 0.4 beat before the beat, the in-point on that beat is played into —
a period later the playhead has moved by exactly what was rendered (it jumped 8269 frames, 188 ms, to the in-point),
then into the loop and round it frame for frame; a 1/8 and a 1/4 beat loop, shorter than the way to their in-point, are
kept and looped (they were dropped as relocations: the press did nothing); 1/2 beat 0.19 beat early no jump (3928 frames
before); a paused deck stays where it is, PLAY then plays into the loop; BEAT JUMP meanwhile moves the loop and the wait
with it; a seek that lands 0.3 beat before the waiting in-point (PLAY in phase with SYNC moves the playhead up to half a
beat) keeps the wait and plays into the loop in phase (the wait ended at a relocation, and the render pulled the
playhead 6202 frames onto the in-point); LOOP IN on the beat ahead then LOOP OUT at once waits too; pressed after the
beat, with SLIP, and with QUANTIZE off as before

### transport.jog_paused
(l.179 until release A63)

the jog on a paused deck (test player 4, FINDINGS Addendum 75, the DJ review's PLATTER-8 and TRANSPORT-6 and their
checks; tests/transport_test.c [4], 22 checks since test player 6g's fix round, 21 before): a turn that is not a VINYL
scratch — by the platter's side, or in CDJ mode (since test player 6g's fix round, DECISIONS Q249, once a SEARCH tap has
paused the deck: on its cue point the turn is ignored, the playhead where it was) — moves the paused playhead 1.8 s a
platter turn (384 of the MDJ-900's 3840 counts: 7939 frames, +-1), back too, the other way with REV, clamped at the
track's start and before its end (no end of track), heard while it moves and silent after, out of and back into the
pause's silence without a click; CUE then sets the cue there (pressed while the scrub is still on its way: where the
counts put the playhead); no slip from a plain pause; with MASTER TEMPO on the first count is heard at once and the
stretcher is left as it was (not fed, not reset); PLAY plays on from there, a hand on the top takes over, a playing
deck's jog still nudges; in SLIP PAUSE it moves the paused playhead while the shadow runs on, and with MASTER TEMPO a
PLAY (or a CUE) meanwhile lands where it lands without the search (the stretcher's frozen look-ahead given back to the
shadow); with MASTER TEMPO a turn right after a pause waits for the stretcher's tail, so none of the music before the
pause comes out after the scrub (started at once, it left that tail in the stretcher, which came out after the scrub); a
search into a window that cannot fill ends 1 s after the last count, its forced render with it (it read the window every
period while the deck stayed paused)

### transport.slip_pause
(l.180 until release A63)

SLIP PAUSE in VINYL mode only (test player 5, FINDINGS Addendum 76 §2, Sander's choice, DECISIONS Q116, "Do what Pioneer
does on their players": the CDJ-2000NXS2's manual p.27 starts slip pausing with "Set the jog mode to VINYL.";
tests/transport_test.c [5], 10 checks): in CDJ mode PLAY/PAUSE with SLIP on is a plain pause — not slipping, the
position and the shadow standing 1 s, PLAY playing on from there (it was a SLIP PAUSE in both modes) — and a slip
already running then (a 1-beat loop, slip reverse) is over, as on a CDJ (measured, release A65; until then its shadow
was held through the pause): PLAY begins a new one, and LOOP EXIT or REV off lands where the track would have been since
then; in VINYL mode the SLIP PAUSE as before (Addendum 52), its shadow 1 s on and PLAY landing on it; the mode at the
pause decides, and CDJ mode, switched on in a SLIP PAUSE, ends the slip: PLAY goes on from where the deck stood (as on a
CDJ, release A65; until then it landed on the shadow)

### transport.slip_set_paused
(l.181 until release A63)

a loop or REV set on a plain pause with SLIP on slips from PLAY on (test player 5, FINDINGS Addendum 76 §3, Sander's
choice, DECISIONS Q121; tests/transport_test.c [6], 14 checks): in CDJ and in VINYL mode, AUTO LOOP 4, LOOP IN and OUT,
RELOOP or REV on a deck paused 1 s, PLAY, then LOOP EXIT or REV off: where the track would have been since that PLAY
(beats 14, 13, 7, 10; it played on where it was before), and test player 4's rule stays: nothing slips during the pause,
the shadow on the paused clock; SLIP off, or no loop and no REV: no slip; with a VINYL start the shadow runs at the
tempo from the PLAY; an AUTO LOOP waiting for the playhead (QUANTIZE) the same; PLAY in phase with SYNC
(mdj_deck_seek_in_phase, the app's align right after the PLAY) starts the background from the phased position (14.25), a
hot cue's relocation or a later in-phase seek leaves it on the PLAY's timeline (14)

### transport.search_tap
(l.182 until release A63)

SEARCH's tap step on a paused deck (test player 5, FINDINGS Addendum 76 §4, Sander's choice, DECISIONS Q118;
tests/transport_test.c [7], 14 checks): a tap moves the paused playhead exactly one step, half a CD frame, 1/150 s (294
frames at 44.1 kHz, 320 source frames of a 48 kHz track), heard as the frame search's scrub and silent after, back or
forward, twice, the other way with REV (as its scan goes), clamped at the track's start; held, the step only for 52
periods (302 ms), the 4x scan from the first period that starts 300 ms (13230 frames) after the press, the deck still
paused after; let go at 296 ms the step only; a playing deck scans from the press as before; CUE right after a tap sets
the cue on the step, PLAY right after it plays from the step (a jog count's PLAY still from the playhead); with MASTER
TEMPO a tap at once after the pause is taken once the stretcher's tail has played; PLAY while SEARCH is held: from the
step, the scan at once

### syscall_audit.table
(l.183 until release A63)

syscall_audit.py's 2.6.31 table against the stock kernel (test player 4, FINDINGS Addendum 75): none of the 30 slots
Gemini's sys_call_table sends to sys_ni_syscall — ppoll, pselect6 and epoll_pwait among them — is in the table, and each
of the 14 musl time64 calls it allows falls back to a call in it (its selftest's line; until test player 4 the table
listed ppoll, which the unit lacks, and allowed ppoll_time64; the ARMv5 audit leg checks every traced call against it);
since Addendum 75 §17 the 30 pinned whole, their sorted name/number pairs on the line, as built from the stock kernel's
sys_call_table (the verifier of test player 4 renamed alarm to vhangup, and the count, the table's size and the three
names on the old line all still passed while the audit allowed alarm again), and three planted lists — alarm renamed
vhangup, alarm misspelt alarmx, alarm renumbered 28 — refused by the same check, each caught by the comparison with the
pin alone (with it dropped none is). Not pinned: the 2.6.31 table's names beyond those 30, but for how many there are
(296)

### prolink_interop.self
(l.184 until release A63)

prolink_interop.py's beat accounting (Addendum 58 review F8, F21 and the check of its fixes; --selftest, no root
needed): accounting() itself, the code the three network legs run (its pass formula was the selftest's own copy: the
check of the fixes), on made-up sessions at player 2 — two beats lost in a row with one counted fail (one gap, two beats
missing: the gap count let it pass), a second superseded beat fails in every mode (the ThreadSanitizer and ARMv5
sessions allowed 3), a beat counted as superseded that player 2 received fails (by its posting's time against player 2's
clock: it let a loss elsewhere through, F21's second case), a superseded count without its log line fails, one beat lost
and counted passes; and the limits on the beats sent, later than 2 ms and dropped, natively and in the slow sessions;
since the seventh review (gate-10) a session just past each tolerance the others left loose fails — four beats dropped
in a slow session (3 allowed), a counted beat 140 ms from one player 2 received (the 150 ms rule), a beat received twice
0.4 beat apart (the half-beat rule): with its bound widened (3 to 4 or 9, 150 ms to 130 or 10, half a beat to 0.39 or
0.1) each passed; since its eighth review (gate-5) three more — a counted superseded beat that is neither near a beat
player 2 received nor inside a gap of its stream (F21's own class: the g-is-None arm), one with no posting in the trace,
and a gap of 1.58 beats (the bound is the posting's own next beat, 469 ms, not 500) — and a session on which
accounting() raises is a failure of its own, so a dropped rule gives a FAIL line, not a traceback. Swept, 67 single
edits: 54 of the 67 edits fail the selftest, and the 13 rows that do not are the 10 distinct edits selftest()'s
docstring names; each of these has a session only it catches (the statistics-line guard; the beat thread's three limits
together and one by one; the superseded limit; the count against the log's lines; the beat-twice rule; the no-posting
arm; the superseded rule and both its arms; a superseded beat explaining a beat its gap lacks; the 40-beat minimum and
the unexplained-loss rule; SUPERSEDED_MAX, the slow and native dropped limits, the gap rule's 1.5 beats and its use of
the posting's next beat, a gap's missing count less one, the half-beat rule, the 150 ms rule), 54 of the 67 fail the
selftest and the 13 rows that do not are 10 distinct edits. Not pinned, as selftest()'s docstring lists word for word:
three guards and a default no session can reach — the no-offset half of the no-posting arm, clock_offset()'s empty-input
return and its no-offset return, and accounting()'s default of 9 for the nearest received beat (the last three named
since the fix-up round's G-chk1-6) — clock_offset()'s 3 ms tolerance in both its uses, its eight-beat seed and its
median (sections 15's G-chk-2 and G-chk-3), a bound moved by less than its session's margin (150 to 149 ms, half a beat
to 0.41), and the selftest's own three standalone checks; the sessions and the changed figures counted

### replace_order.self
(l.185 until release A63)

replace_order.py's selftest (Addendum 58 sixth review critic-3; its seventh review's gate-2, stick-1 and gate-4 and that
review's fix-up; its eighth review's gate-1 and gate-2 and its fix-up round's G-chk1-4; its ninth review's gate-4, the
text only): the order checker catches each planted bad trace and passes each good one — a sync() and a syncfs(); a
replace whose temp is not written and fsync'd before its rename (unsynced, fsync'd only after it, opened for writing
again after its fsync, only opened read-only, or written only before an earlier rename of that name), whose temp's
folder is not fsync'd between the rename and the let-go (or only before the rename), whose renamed file is fsync'd
before the temp's folder or only through the held descriptor, whose old file is let go before that fsync, never closed,
not held (or held for writing), or whose folder is not fsync'd after the close; a first save without the folder fsync,
the renamed file's or the folder's after it, or with them out of order or on a descriptor of PATH from before the
lookup, one whose lookup came before the temp was written or failed with EACCES, or with PATH opened or made between its
lookup and its rename (boot4-7: open, openat, creat, mknod, mknodat, link, linkat, symlink, symlinkat, rename,
renameat); the cue pair's EXT temp written or fsync'd after the DAT's rename, only opened read-only before it, the EXT
renamed first with the DAT temp written after it, or a second pair's EXT temp written after that pair's DAT rename (the
first pair's write is not its); --expect either way; --mdj-new without a mkdir of MDJ/, with the root fsync'd after an
open in MDJ/, or a PIONEER/ that is not the stick's or is fsync'd before the mkdir or after the root; --diag with the
sixth round's order (the mkdirs, then one chain: stick-1; also below a MDJ/ made durable first), a PIONEER/ fsync before
a mkdir, after the parent's first fsync, left out for MDJ/, or of another tree, of / or inside MDJ/ (gate-4 and the
fix-up), a folder made outside MDJ/, a deepest parent fsync'd before the deepest mkdir (a FAIL line, no longer a
traceback), the chain walk top-down, finished after the rename or met only by a fsync from before the top-most mkdir, a
file created (open, openat, creat), renamed in (renameat) or a folder made (mkdirat) in a new folder before its parent's
fsync, a folder's own fsync on the descriptor number PIONEER/ had (the player reuses its numbers), a bad replace inside
a diagnostics trace, and a diagnostics trace in which nothing is written in a new folder (empty or truncated); and it
passes the good traces (a replace, a first save, the cue pair, MDJ/ made, the diag made one level at a time on the three
sticks, every folder on one descriptor number, a stick mounted in a folder named MDJ). Since the eighth review (gate-1)
three more plants — a first save whose ENOENT lookup sits between two write opens of the temp, a --mdj-new trace whose
mkdir of MDJ/ failed EEXIST with PIONEER/ and the root fsync'd after it, and a --diag trace whose only create is in a
pre-existing folder — and, since its fix-up round (G-chk1-4), two more plants and four more good traces: a new folder
removed and made again with nothing fsync'd after the second mkdir, a bad replace onto a name holding MDJ_DIAG (only the
flag's own rename, by its source, is left out of the replace rules), two replaces of the same file one after the other,
a --mdj-new trace whose root is fsync'd before MDJ/'s mkdir as well as after, a --diag trace on a stick that already has
MDJ/ and MDJ/diag, and a rename that failed (nothing moved: neither a replace nor counted by --expect). Swept, 222
single edits — each of the 21 rules dropped in turn, the fix round's 100 loosenings and, added by the fix-up round,
every one of the eighth review's gate reviewer's own 101, which the fix round had not run: each of these 14 rules has a
plant only it catches, so dropping it fails the selftest — :88, :95, :100, :106, :108, :116, :119, :125, :126, :145,
:149, :165, :167, :168; :98 has no plant of its own and cannot have one while fd_new is empty whenever fd_dir is (the
rule after it refuses the same trace), so it is pinned only by the message its plant must carry; and these 6 are caught
as a plant that raises — :92, :99, :104, :107, :143, :161, the line after each using the value the rule guards against,
an index out of an empty list or a None where a number or a path is wanted — which the selftest reports as a RAISED line
and a lower count, not a traceback (gate-2). 182 of the 201 loosenings lower a count or fail a good trace. Not pinned,
as selftest()'s docstring names them one by one: the 19 rows that do not are 13 distinct edits — three met by another
rule, four stricter so they cannot let a bad trace through, two differing only on a trace the player cannot make (one of
them, the chain walk begun at the deepest mkdir, accepts what check() refuses on a trace with a folder removed and made
again: measured, G-chk2-1; the player has no rmdir), and four unreachable and measured so (a descriptor counted live at
the index it is opened or closed at, and fsyncs_of()'s window widened by one call at either bound: 0 occurrences over
the 84 plants, the 14 good traces and the 10 real straces the gate feeds this checker)

### syscall_audit.self
(l.186 until release A63)

syscall_audit.py's selftest (Addendum 58 seventh review gate-9, its eighth review critic-3, its fix-up round's G-chk1-2
and G-chk1-3; no qemu, no binary): the parser catches its 34 planted calls and passes its 5 harmless ones, and the audit
itself, run as the ARMv5 leg runs it, refuses an --extra trace that adds nothing — missing, empty, or holding no traced
call (qemu's own error line) — each with its own message, and fails before it traces anything (an empty one passed
silently, a missing one failed with a traceback); a traced one is read; and four malformed command lines are refused
with the usage line and the exit 2 the module docstring names (--extra last, --extra without an =, fewer than four
paths, no argument: critic-3 — the guard gate-9 added was unpinned, and without it a malformed --extra raised). Swept,
73 single edits: each of these has a plant only it catches — each of DENY's 11 names, /dev/mtd, /dev/ubi, /dev/mem,
/dev/kmem and /dev/port, /sys/uid, /sys/module/otp and /sys/module/unique_id, a write-open under /proc and one under
/sys, creat() counted as a write, each of O_WRONLY, O_RDWR, O_CREAT, O_TRUNC and O_APPEND in that test,
open()/openat()/creat() as path calls, both path normalisations, mknod(), mknodat() and both MTD majors,
ubi/mtd/jffs2/yaffs in the mount test, and the guard that skips a call whose path qemu rendered as a pointer instead of
a string (the last six from G-chk1-2, which found that claim saying every alternative while those had no plant) — as do
read_trace()'s three refusals and its result, the audit's exit 3 and its refusing before it traces or makes its work
folder, and the argument guard's four arms. 69 of the 73 fail the selftest, 49 of them through the module-level assert
on the plants, which raises rather than printing a FAIL line. Since test player 4 (FINDINGS Addendum 75) it also checks
the 2.6.31 table and the musl fallback set against the 30 slots the stock kernel leaves empty, on a line of its own that
a leg of its own pins (a failure there fails this line too); since its §17 the 30 are pinned whole, their sorted
name/number pairs, and three planted lists — alarm renamed vhangup, alarm misspelt alarmx, alarm renumbered 28 — must
each be refused by the same check, each caught by the comparison with the pin alone (with it dropped none is), counted
on this line too (the verifier of test player 4 renamed alarm to vhangup, and both lines still passed while the audit
allowed alarm again). Not pinned, as selftest()'s docstring lists word for word: the rest of the 2.6.31 table, its names
beyond those 30 (only how many there are, 296), and the unexpected-syscall count (no binary is traced here: the
ARM-gated audit leg does that), and the two guards on the parser's plants, the only 4 of the 73 the summary line does
not see — either one alone can go while the other still catches a parser regression, and with both gone a parser
regression is unseen as well, measured (G-chk1-3)

### stall_check.self
(l.187 until release A63)

stall_check.py --selftest (Addendum 58 sixth review critic-3, seventh review gate-1 and its two checks, eighth review
gate-3, gate-4 and beats-1, its fix-up round's G-chk1-1): 64 synthetic traces, each caught by its own rule and no other,
and 9 clean traces at the bounds that must pass; a plant that raises is a FAIL line, not a traceback. Swept, 212 single
edits — each of the 28 rules dropped in turn, each mode's use of judge(), aimed() and counters() severed and each mode
body replaced by return 0, and 152 loosenings of a bound, a flag test or a parsing step, with each numeric bound then
walked value by value past its plant — and each of these rules has a plant only it catches: judge()'s block-trace guard,
sent at once, a send or count without its posting, a frame never heard, the early/late window, the twice rule and its
other half (a beat both sent and counted), the gap rule, a skipped number; aimed()'s missed outcome; both counters, each
planted one short and one over; the trim mode's superseded guard, its 50 beats, its five-aim guard, its sync_trim_us and
walk minimums (a plant per arm), --moved, --seams and --unjudged; the claim mode's per-outcome aim count, its superseded
guard and its 50 beats; the rate mode's aimed-stall rule (a plant per arm); the stall mode's six-of-each (one plant for
the per-outcome arm, one for the total); and the sync mode's stall-and-point count (a plant per arm), its lock before
the first stall (one for the 0.01-beat band, one for the locked flag), its 250 ms relock, its unlocked-again arm and its
pitch band. Each mode's use of each shared rule has one too, the sync mode's return 0 included, and 202 of the 212 edits
fail the selftest (EARLY_US to 1.2 ms, LATE_US past 1.7 ms, EARLY_TOL_US to 2.15, MIN_AIMS by one on either stall
outcome, MIN_CLAIM by one, the twice window to 4 ms, the gap rule to 1.503 beats, aimed()'s 100 ms window and its
off-time arm, kept(), the sync bands and windows, the rate mode's PITCH/JOG pattern, heard()'s loop folding and its
nearest-to-due choice). Not pinned, as selftest()'s docstring lists word for word: the 10 rows that leave the counts
unchanged, 8 distinct edits — a bound moved by less than its plant's margin, each margin walked (EARLY_US up to 1.199
ms, LATE_US up to 1.700, EARLY_TOL_US up to 2.149, the twice window down to 4.037 and the gap rule up to 1.502 beats),
the tolerated-early list computed when --early is 0 (no verdict changes), and main()'s own argument handling: the
--early default, the option set --trim accepts, and --selftest with an extra argument

### outclock.host
(l.188 until release A63)

outclock_test (Addendum 55 review finding 4) under ASan+UBSan: where the DAC is, against a simulated output with ALSA's
semantics (a DAC taking frames from a queue at 44.1 kHz, a writer that blocks for a period of room, DELAY after each
write) — within 3 source frames of the frame actually at the DAC at any moment, at 4 geometries and two tempos, through
loops wrapping inside a period, jumps with and without the rewind, a thread waking up to 10 ms late, an xrun (nothing
claimed until the queue is known again), a track load, PLAY after a pause; the lead of a seek; the old constant
(periods - 1/2 behind the render) measured a period early

### lib.host
(l.189 until release A63)

lib_test (Addendum 55) under ASan+UBSan on the real export: the library's arrays sized to its rows (the export's tracks:
about 410 KB, not the caps' 2.5 MB — locked RAM on the unit), names resolved, an empty and a missing library, a cap that
holds; the export with its playlist tables hidden (tracks and no playlists: the empty tables freed) and the playlist
view on it — BROWSE opens nothing at any row (Addendum 55 review finding 1: it read the freed table), the view draws

### keylock.build
(l.190 until release A63)

keylock_test builds

### keylock.splice
(l.191 until release A63)

keylock: the two-tone splice test (Addenda 29, 41) pinned to SoundTouch (test player 5; Sander's decision of 2026-11-21,
DECISIONS Q131, 'Pin SoundTouch exactly'; FINDINGS Addendum 76 §9; tests/keylock_test.c splice): at each ratio its
splice measure was taken at for him, 0.94, 0.98, 1.02, 1.06, 1.08, 1.10 and 1.16, and at 1.0, the whole output on the
two tones (6 s of 440 + 1320 Hz) is SoundTouch 2.4.1's own, bit for bit: its length and hash pinned from the library's
own TDStretch (the keylock bench's integer build, fed the same tones), which the keylock gives too, so any change to the
output fails; and the worst 0.5 s block against the two-tone fit holds that ratio's measured level, 21.88 to 44.69 dB
(89.71 at 1.0), in place of Addendum 29's 30 dB floor, the WSOLA's, which SoundTouch's weighting of its search towards
the seek's middle does not meet on these tones (Addendum 76 §5); at each the duration within 2 % and the pitch, at 1.0
the identity; and the run at 1.08 with [1] to [6] and the run at 1.0 pass, as before

### keylock.host
(l.192 until release A63)

the keylock is SoundTouch 2.4.1's TDStretch in integer C, its splice search spread over the audio periods (test player
5, FINDINGS Addendum 76 §1, Sander's choice, DECISIONS Q127; src/dj/mdj_keylock.h; tests/keylock_test.c [1] to [6], 19
checks): [1] 4 s of integer synthetic material (the same samples on every build) at +2, +6 and -6 %, 256-frame blocks in
the deck's pattern: the output's hash is the keylock bench's candidate B's (work/keylock_bench/src/cand_b.c, itself
bit-identical to the library's own build); [2] the spread search the same as the library's order (the whole search when
a sequence is made), bit for bit, in blocks of 64, 1000 and 4096 frames and with the tempo moving across the seek's and
the sequence's steps; [3] in 256-frame periods at most a period's share of the candidates (83-86; the library's order
makes a whole search, 793-837, in one: 3.3-3.5 M ARM instructions); [4] on a ramp naming its frames, the frame heard
next (mdj_kl_heard: the landing of test player 4's fix 9) exactly the frame that comes out, the nominal one near it and
moving by exactly the tempo; [5] the KEY SHIFT's extremes (tempo 0.5 and 2.0): the duration and the pitch, and tempo
moves (1.0, 1.25, 0.8) followed within 1 %; [6] the integer square root against the bench's: every check passes, on the
host

### keylock.asan
(l.193 until release A63)

keylock_test under ASan+UBSan with leak checks (test player 5, FINDINGS Addendum 76 §1): at 1.08 the duration and the
pitch and the two-tone pins of Sander's decision of 2026-11-21, DECISIONS Q131, at 1.08 (the whole output on the two
tones SoundTouch 2.4.1's own, bit for bit, and the splice measure at its measured level; since Build C, FINDINGS
Addendum 76 §19: the run printed them, the leg read only the duration and the pitch), the four checks of the tempo, none
failing, its [1] to [6] (19 checks) and the identity at 1.0, as on the host; every stretcher freed, no sanitizer report
(the port spells its wrapping out in unsigned arithmetic: no -fwrapv here); since release A59 (FINDINGS Addendum 82 §2:
test player 5's Build C check planted a wrong pin at a ratio other than 1.08, and this leg passed it) also the splice
test's eight ratios (splice), as the host's and the 32-bit legs run them: each ratio's length and hash SoundTouch
2.4.1's own and its measured level, the duration, the pitch, the identity at 1.0

### bigfont.host
(l.194 until release A63)

bigfont_test: the big font (MDJ_F_BIG, 16x32) keeps glyphs only for what the player draws in it (gen/mkfonts.py BIG_HAS:
the BPM, the time, DIAGNOSTICS, and '?'), the rest blank for the image's room — each kept character draws, a blanked one
does not (host and ASan+UBSan); and the player draws with MDJ_F_BIG at exactly those 3 places (a new use must add its
characters to BIG_HAS)

### ui.build
(l.195 until release A63)

ui_test builds

### ui.host
(l.196 until release A63)

ui_test renders deck + browser from the real export

### ui.memory_cues
(l.197 until release A63)

ui_test: named memory cues (an active loop drawn as a double marker) and the beat countdown render (MEMDEMO, Addendum
53)

### onbox.compile
(l.198 until release A63)

mdj_input_test / mdj_output_test compile

### input_tool.host
(l.199 until release A63)

mdj_input_test fed a file of records (Addendum 58 review F23; tests/input_tool_check.py), host and under ASan+UBSan: a
line per ladder press with its key or the MDJ_KEYMAP.txt line to write, and one at its release with the lowest and
highest reading (the driver re-latches a held button's reading every 30 ms: it printed a 'down' line each time), the
record only when it changes or carries a jog or browse delta (it printed every read while anything was held: thousands a
press), each jog delta (BRINGUP step 4 sums them), each fader step and its resting value, nothing for the bytes the
driver never writes or the knobs' jitter; -u 0x15 labels as the MDJ-500; a roll from one button to the next with no idle
record between printed as two presses (second review S12), and a press whose first reading is 49 counts off the settled
one as one (the third review: the split moved from 49 to 100 counts)

### output_tool.no_paths
(l.200 until release A63)

mdj_output_test takes no device paths (Addendum 58 review G4: an argument can name any node, /dev/mtd0 included): given
two writable files as arguments it leaves both untouched and opens only /dev/keyb, which is absent here, so it stops at
once

### ledproto.host
(l.201 until release A63)

ledproto_test (Addendum 38): /dev/keyb 14-byte records are SET/CLEAR masks (not a state bitmap) replayed through a model
of the driver's activeLeds; every record carries USB mux = 1 (the stick), MIDI only on request; LED walk; LED_NAME=bit
keymap lines, by themselves and through the player's reader; test player C: the MDJ-900's own LED map (unit types 0x0d,
measured, and 0x05: PLAY 0, CUE 2, LOOP IN 4, LOOP OUT 5, LINK 6, VINYL 7, HOT CUE 4 8, HOT CUE 1-3 9-11, KEYLOCK 12,
USB 13, AUTO LOOP 2-16 16-19, REV 20, SLIP 21; bits 1 and 3 unused), the other unit types' as they were, LED_NAME=bit
holding in either order, and the records it makes

### ledproto.asan
(l.202 until release A63)

ledproto_test under ASan+UBSan (Addendum 58 review F27: Addendum 58 said its LED defaults ran under the sanitizers, and
no leg did; F22: the LED_NAME=bit lines parsed with strtol, what may follow the bit; through the player's reader, each
refusal logged by its line number under the keys' cap)

### audio_safety.host
(l.203 until release A63)

audio_safety_test (Addendum 58), host and under ASan+UBSan: the S/PDIF mirror's writes never block the audio thread
(AUD-6: the PCM core takes a write's blocking mode from the substream, which only the open and a PREPARE set, and the
mirror set O_NONBLOCK after its PREPARE: blocking until its first xrun; a model of that rule), and a crash mutes the
outputs first (AUD-7: the stock app's settle signal is 186 ms of full-scale DC and it never mutes at its start): each
fatal signal sends E600 1 and still ends the process by that signal; so does a stack overflow, on the main thread and on
a thread mdj_thread_start started (review F30: the handler runs on an alternate signal stack); --pcm and --pcm2 refuse
an MTD or memory device before any ioctl (review G4)

### display_safety.host
(l.204 until release A63)

display_safety_test (Addendum 58, SAFETY D1), host and under ASan+UBSan: after a takeover the panel shows fb0 (INIT-5:
the killed stock app may have left HW_LCDIF_NEXT_BUF on its own buffer; against a model of the stock fbdev, the open
pans nothing, review G1, and mdj_fb_pan0 pans once to page 0; no blank of any kind) and the console's 600 s blank is
disarmed as the stock app's init lcd does it (INIT-6: a blank oopses the panel driver and the LCD stays dark until a
power-cycle): exactly ESC[?25l ESC[9] reach a pty standing in for tty0; a regular file, a missing path, /dev/null and a
character device that is not a terminal in its place are left alone (review G4: a terminal, not only a character
device); an MTD device, an mtdblock and a memory device are refused by number as --fb, --tty0, --keyb, --vfd and the jog
display, before any ioctl, mmap or write (crafted numbers, model nodes, the real /dev/null, /dev/zero and /dev/full);
one page (the stock kernel's, FINDINGS Addendum 60: drawn into, it flickered): frames drawn into a frame of RAM, nothing
reaching fb0 before the flip, which copies the frame as drawn or turned 180 degrees (its pixels in reverse order), the
frame drawn staying upright for the screenshots, drawn live as before without the RAM; turned by default on unit types
0x0d and 0x05 only, ROTATE=0|180 in MDJ_KEYMAP.txt over it, any other value refused; two pages: the pan as before, the
page turned in place first; test player C: one page, only the 16-byte spans that differ from the frame last presented
reach fb0 (nothing when nothing changed, one span for one pixel, upright or turned; 400 frames of random edits each
checked against what changed), the whole frame at the first flip, after a change of the way round and every 128th; the
two buffers (Addendum 74, SAFETY D8; the panel driver's node and the LCDIF modelled, its refresh latching NEXT_BUF):
from all 8 states of the driver's record, NEXT_BUF and the panel at 4 refresh phases the normalization (one flip, at
least 100 ms, then one mmap of 0x3FC00 at offset 0) leaves the record and the panel on fb0, and each of its steps is
needed; 40 frames at 60, 31 and 25 Hz refreshes, upright and turned, drawn whole into the hidden buffer, never into the
one the panel scans or is about to latch nor before a refresh has passed, each shown at the next refresh, no pan; every
exit (clean with either buffer on show; crashes with fb1 on show, before a latch, inside the normalization; a crash and
our next start) followed by a stock app that shows every frame it draws; every refusal (the node missing or held,
another number, a memory, MTD or mxs_viim device behind it, the flip or the mapping refused, fb0 not the kernel's)
leaves the copy as it was; the node and mxs_viim refused as --fb; since test player 5 (FINDINGS Addendum 76, DECISIONS
Q130) the panel's refresh measured at the start (since test player 6e measured again while no track plays when the rule
refused it, in the first 5 minutes: refresh_retry_test, below), against a model of the stock kernel's FBIO_WAITFORVSYNC
(the VSYNC edge, its status latched since boot, the waiter's wake-up): 12 waits after the mapping, on fb0, a pointer to
0, none in the copy, none once the main loop runs; since test player 5.1 (FINDINGS Addendum 77) judged by Sander's rule
of 2026-11-22 (DECISIONS Q136: the ten refreshes after the second wait at most 2 ms apart and all within 15-25 ms, the
boot stream's 19.12 ms only a sanity check in the log): taken at the first unit's measured 18.68 ms (refused before),
the boot stream's 19.116 ms, 15 and 25 ms, a 60 Hz and a 22 ms panel, with an edge inside the first wait's wake-up and
with the waiter 0-0.9 ms late (drawn again the median + 2 ms after each flip, the main loop's gate 33.3 ms), refused
with 40 ms and the 40 ms gate as before for a timeout (one wait), a signal, EINVAL, an answer of 0 or 11 (no wait after
it), a waiter 0-4 ms late (more than 2 ms apart), 14, 26, 8 and 50 ms panels and the 12.74, 31.86 and 38.23 ms ones the
boot stream's dividers took before, and at the rule's edges (2 ms apart in, 2.001 and 3 out; 15 and 25 ms in, 14.999 and
25.001 out, one of the ten too; an edge missed, an early return, a clock in 10 ms ticks); its worst case (a 2 ms spread,
the wake-ups 10 ms later at the 2nd wait than at the 12th: the settle 0.2 ms over the true refresh; at 3 ms it would be
0.2 ms short: refused); 4,000 random measurements (wake-ups within 1 ms always taken; every one taken leaves a settle
over the true refresh and the slowest measured); the lines fit the player's buffers; the normalization's starts on a 32
ms panel (refused) and the first unit's 18.68 ms (taken); the main loop as it runs, at 53.5 and 52.3 Hz and at 15 and 25
ms, the LCDIF latching NEXT_BUF at the VSYNC edge, 4 lines before or 12 after it: no frame into the buffer on show or
about to be latched, at least 28 frames a second (27 at 25 ms; about 20.5 with the old fixed 40 ms); drawing turned ==
the upright frame turned, and the loop band's tint applied as written == the read-back it replaces, pixel for pixel
(random frames, the overview and the detail view with a loop)

### ladder.host
(l.205 until release A63)

ladder_test (Addendum 58 and its review), host and under ASan+UBSan: the buttons as the driver reports them, three
resistor ladders (0xFFFFFFFF = none, else bank<<16|adc): an idle record presses nothing (the word:bit decode took every
mapped key for held: phantom presses, cue writes), each default key (the stock app's positions for the keys its handlers
name, UNVERIFIED) down alone within the stock app's |adc - centre| < 40 of its centre (F39: the player took 40 too), the
MDJ-900/1000's loop keys only on those units, a word with another bank's tag ignored; MDJ_KEYMAP.txt
NAME=Bbank:centre[:window] and NAME=- applied, the old word:bit form ignored and counted; NAME=- holds when the unit
type's defaults come after the file, as on the device (F6); a BOM, CRLF or a lone CR, tabs, blanks around the '=',
overlong lines, trailing junk and numbers out of range (F22), each refused line logged by its number, LED lines too, at
most 20 and then a count, the overlong-line notices under a cap of their own (the loads whose log is checked run in a
child, so that a crash or a sanitizer report inside one reaches this log); the jog 1024 on the SSP1 unit types, 2048
elsewhere (F38); the state before the first record idle (F36); two keys one reading presses both logged, exactly when
some reading does (|c1 - c2| <= w1 + w2 - 2), at the load and for the keys mdj_keymap_unit fills in after it (the sixth
review's input-4, the seventh's input-2); the test player's part B: on the MDJ-900 (0x0d, 0x05) each of its 30 buttons
at every reading measured on the first unit gives its key alone, and with SHIFT held the key of its SHIFT label (nothing
for TEXT, SEARCH WINDOW, BPM MODE, LOCK, nor for SETTINGS, MIDI, BPM TAP; since test player 6i, FINDINGS Addendum 96 §1,
SOURCE SELECT USB and LINK their keys, and a key the file puts on a panel button whose own key it does not name not
applied there and logged: the second unit's MENU=B1:2336 leaves the LINK button LINK, LINK=- frees it; a file's key on a
loop key's button logged as an overlap on the MDJ-1000, 0x01), no reading of any bank giving two keys; the other unit
types' defaults as they were; the first unit's five-line MDJ_KEYMAP.txt applied with nothing logged in either order; the
SHIFT line NAME=SHIFT+Bbank:centre[:window] and what it cannot read logged by number; a plain and a shifted key on one
button not an overlap, two shifted ones an overlap; BROWSE_DIR= and JOG_DIR=; test player C: on the MDJ-900 (0x0d, 0x05)
the jog 3840 counts a platter turn (the stock app's figure; 1024 stays on 0x01/0x09) and BROWSE reversed by default, the
file's BROWSE_DIR= and JOG= holding in either order

### cues.host
(l.206 until release A63)

cues_test: cue write-back reproduces rekordbox's own bytes, deck MEMORY/DELETE/hot-loop round trip.
[21]: what a CDJ-2000NXS2 writes itself, as measured (tests/cdj_cues.h, FINDINGS Addendum 109). After each of 30 steps on the
CDJ the player takes the two files, though their lists stand in two orders; the same step on the deck, saved through files,
makes the CDJ's very next files, byte for byte; a list without links, as this player wrote it up to release A64, gets them, and
no other byte of it moves; one that a CDJ has saved over, and deleted in again (two measured ones, 35 more and 2,400 steps at
random by an imitation that is held to the CDJ's own files), comes back whole, and is let alone if a point of ours would be
lost; 36 lists, each right or with one thing wrong, are judged as they should be; and of 12,000 damaged copies each that the
player takes keeps every point, and all else, in the save.
Hot cues D to H, which a CDJ has in the .EXT's old list: what this player saved up to release A64, all eight in the .DAT,
becomes the CDJ's two files, byte for byte; each new one stands by its letter, in the list where a CDJ has it; a track without an
.EXT keeps them in its .DAT; ten pairs that would lose an entry, or a byte of one, are let alone; and in 3,072 steps at
random, on the CDJ (an imitation again) and on the deck by turns, none is lost.
A hot cue that the CDJ has stored beside a .DAT that it refuses, as measured, is the newer one of its letter and comes into that
.DAT; six files that contradict each other in any other way are let alone. If it was deleted again there, as measured
too, the .DAT's own of that letter stays, and comes into the .EXT again. A save of ours into such a track that is cut
between its two files leaves nothing missing, in five ways: what the DJ had deleted is back, and the next load puts both
files right. So it is with the points that lie dead in the .DAT of a track without an .EXT

### jog.host
(l.207 until release A63)

jog_test: jog center display (HT1621 rings / LED ring) frames + stock segment map

### resample.host
(l.208 until release A63)

resample_test: 16-tap windowed sinc bit-transparent at 0%, >= 55 dB SNR, images < -45 dB

### resample.antialias
(l.209 until release A63)

resample_test's anti-aliasing banks (Addendum 52): a tone that folds back at 2x / 4x is attenuated by >= 10 dB, one
inside the band keeps its level, up to 1.25x bit-identical

### sinc_table.regenerates
(l.210 until release A63)

sinc table regenerates identically (gen/mksinc.py)

### sinc_table.half_regenerates
(l.211 until release A63)

the half sinc table the player carries regenerates identically (gen/mksinc.py --half)

### sinc_table.host
(l.212 until release A63)

sinc_table_test: the resampler's sinc banks, phases 33..64 made when the program starts as phases 31..0 reversed
(src/dj/mdj_sinc.h: half the table the image had no room for), == gen/mksinc.py's tables in src/dj/mdj_sinc_table.h, all 5200
entries bit for bit, read back from the arrays the resampler reads (host, and under ASan+UBSan)

### art.host
(l.213 until release A63)

art_test: JPEG decoder vs Pillow (63 files, PSNR >= 38 dB), progressive rejected, scaler

### art.fuzz
(l.214 until release A63)

art_test: JPEG decoder fuzz under ASan+UBSan (5 files x 300 mutations)

### ui.artwork
(l.216 until release A63)

ui_test with artwork: artwork table parsed (all its rows), JPEG decoded into the deck + browser tiles (renders differ from
the no-art ones)

### anlz_read.build
(l.218 until release A63)

the independent ANLZ reader builds (tests/anlz_read.c, used by the soak)

### pdb_read.tracks
(l.219 until release A63)

the export.pdb read by an independent reader (tests/pdb_read.py) has the tracks mdj_library.h reads, the export's pinned
count (tests/libpin.py: the library's size is not written in the tree, DECISIONS Q85); it opens no file to write
(release A63's fix round: it left the track list in /tmp)

### pdb_read.playlists
(l.220 until release A63)

the playlist entries: tests/pdb_read.py and mdj_library.h both read all the export's entries, the count two readers written
from crate-digger's spec give (Addendum 58: the row slots to walk are the low 13 bits of the page header's bytes
0x18-0x1a; the old rule, the u16 at 0x22 when larger than the byte at 0x18, gave fewer: it read 283 or 175 on 284-slot
pages, losing the last slot on five pages and 109 slots on one; index pages hold no rows)

### cues.pyrekordbox
(l.221 until release A63)

rewritten ANLZ files parse with pyrekordbox, a reader that is not ours (tests/pyrb_read.py): cues_test's files, its own new
points and a CDJ's among them. pyrekordbox 0.4.4 knows only what rekordbox writes, and reads no file in which a CDJ has saved
a point. It is told the two forms of an entry that a CDJ has (FINDINGS Addendum 109), and nothing else: another word in that
place, or an entry of another length, still stops it

### parser.fuzz
(l.231 until release A63)

parser fuzz (ASan+UBSan, 3x300 mutations of the real files); an export that parses to no tracks leaves nothing allocated
(LeakSanitizer: the player retries every second — Addendum 53 second review, D)

### src.fuzz
(l.232 until release A63)

audio-reader fuzz (Addendum 41): 500x WAV/AIFF/FLAC + ID3 + raw-header mutations through mdj_src_open/decode/seek under
ASan+UBSan (a corrupt stick file must reject or play garbage, never crash)

### pcm_window.tsan
(l.233 until release A63; audio_ring.tsan until release A65, which looked at a ring of mdj_audio.h as well that the
player had not used since Addendum 51)

TSan (Addendum 41): the window of decoded sound (mdj_pcm.h), handed from the decoder to the audio thread without a lock,
on the synthetic track and on track A where it is there. With tests/tsan.supp, which names the one race that is none on
the unit's single core and says why, there is no other; without it TSan does find that one, so the check is real

### fonts.regenerate
(l.235 until release A63)

fonts regenerate identically from Spleen 2.1.0 (gen/mkfonts.py)

### checker.dry_run
(l.237 until release A63)

mdj_checker.sh + checker_wrapper.sh syntax (host /bin/sh); the MDJ_DRYRUN decision path runs and changes nothing
(Addendum 40/42)

### link.tsan
(l.238 until release A63)

TSan (Addendum 53): the LINK file server thread against its caller — link_test (serve_on toggled under it, a restart,
the statistics) and the player's LINK session (the library job on its worker thread, twice) — race-free with NO
suppression; each leg gates (review finding 6)

### plnet.tsan
(l.239 until release A63)

TSan (Addendum 55): the Pro DJ Link beat thread against the main loop's posts (the mailbox, the broadcast address, the
statistics, close) — plnet_test race-free with NO suppression

### beatclaim.tsan
(l.240 until release A63)

TSan (Addendum 58 review F17): the claim word between the beat thread and the main loop's posts — beatclaim_test
race-free with NO suppression

### probe.host
(l.241 until release A63)

mdj_probe (Addendum 40) builds warning-free and runs on the host with 0 failures (CLOCK_MONOTONIC, ring_barrier's
500-round lockstep handshake (Sander's decision, 2026-11-13; 2000 before) with a second thread, each buffer whole, its
acquire loads and release stores the player's own (Sander's decision at the ninth review's triage, 2026-11-13; gcc's own
in this host build, plain moves on x86-64; in the image's probe src/atomics_mt.c's calls, whose release stores call the
kernel's compare-and-swap helper), its line giving the ring's time (the same triage), pthreads, mmap/mprotect;
SCHED_FIFO may WARN without privilege; malloc_2mb allocates 2 MiB through a volatile pointer, so the compiler cannot
remove it, and writes and reads back a byte in each 4 KiB page: the fix Addendum 44 §1 gave for the 12 MB line, which
was vacuous)

### probe.one_cpu
(l.242 until release A63)

mdj_probe under a model of the unit's scheduler (tests/probe_tick_test.py; in the unit's first report the probe printed
nothing after its nanosleep line until its 30 s watchdog stopped it): built as above and run on ONE CPU with
tests/probe_tick_shim.c's model of that kernel's sched_yield (each call spends 10 ms of the caller's CPU: one of the
unit's ticks), it prints each check OK once (sched_fifo may WARN) and 'done: 0 fail', no watchdog, and never calls
sched_yield (the model logs each call: none), its waits doing without it (Sander's decision, 2026-11-07), which at 500
rounds no timing shows, and its ring_barrier line gives the ring's time (Sander's decision at the ninth review's triage,
2026-11-13): 'OK 500 lockstep acquire/release handshakes, no torn buffer, in N ms', N at least 250 ms (half the 500
rounds' naps of 1 ms: elapsed time, not CPU time) and at most the run's own time; a copy with the unit's ring, 2000
rounds whose two waits yield, runs into the 30 s watchdog, whose line names ring_barrier and 1 to 1999 of 2000 rounds
done; the same yielding waits at the probe's own 500 rounds (Sander's decision, 2026-11-13: RING_ROUNDS 2000 -> 500)
finish under the watchdog, each check OK (sched_fifo may WARN), 'done: 0 fail', after at least 999 of the model's
yields, two a round but the first (main posts round 1 before the ring's thread first runs: 999 is the floor, to which
Sander's decision of 2026-11-14 allowed lowering 1000), each a whole 10 ms tick, as tick-bound wake-ups would cost on
the unit (about 11 s; 2000 rounds hit the watchdog): the decision's margin, and that copy's ring_barrier line's time
covers those yields, at least 9 ms a yield and at most the run's own time: the line measures that margin; a call held in
uname, pthread_create or socket (with a shorter alarm) gives the line naming uname, ring_barrier with 0 of 500 rounds
done, sockets; each watchdog line starts 'PROBE watchdog', says FAIL, is followed by '== mdj_probe done: watchdog =='
and no 'N fail, M warn' summary (so mdj_report_check.py's G5 fails it), and the probe exits 0; a copy whose producer
tears round 50 prints 'PROBE ring_barrier FAIL torn buffer in round 50 of 500' once and then finishes as usual (every
other check OK, sched_fifo may WARN, 'done: 1 fail', no watchdog, exit 0), and a copy that also lacks the release of the
producer prints that line at once, before the watchdog's (ring_barrier, 49 of 500 rounds done); under the smallest
address-space limit (RLIMIT_AS, ulimit -v) the plain probe runs under, its malloc_2mb line FAILs, 'malloc(2097152)
failed', and it still ends with its summary, exit 0, and with 3 MiB more the line says OK. Not pinned, as the test's
docstring lists word for word: that the ring's waits block, beyond doing without sched_yield (a copy whose waits are
empty spins passes every check, --arm's and --arm926's too: [1] counts calls of libc's sched_yield(), the symbol the
shim replaces: not sleeps, and not a yield through thrd_yield() or syscall(SYS_sched_yield) (a copy whose producer's
wait uses either passes every check, --arm's and --arm926's too), and in the host build only: ARM builds with one
yielding wait pass --arm and --arm926); that the ring's loads are the player's acquire loads (atomics_mt.c's
compare-and-swap of 0 with 0 calls the kernel's helper only when the word reads 0, so the helper-page counts see the
release stores: a copy whose RING_ACQ is a plain load passes every check, --arm's and --arm926's too; the host build's
copies want RING_ACQ in both waits, a spelling); the volatile of malloc_2mb; [5] cannot see a compiler removing the
allocation (gcc never did), so only --arm guards the shipped binary's, by its filter run (on an x86-64 host) and its
helper-page run (the call right after its 2 MiB mmap2 is the allocator's compare-and-swap); the torn path on ARM (run by
hand only: Sander decided on 2026-11-13 against an ARM torn-buffer leg); which elapsed clock the ring's line reads (a
copy timing the ring on CLOCK_REALTIME passes every check, --arm's too)

### netd.host
(l.243 until release A63)

mdj_netd (Addenda 39, 50) builds warning-free and passes over loopback: file service (PUT/GET/LS byte-exact), log stream
(backlog + live), beacon, framebuffer SHOT (exact pixels), RESTART (SIGTERMs mdj_player, arms the override), shell on a
pty; and with a token (Addendum 50) the shell/log/files require a correct AUTH line and the beacon stays open

### net_client.commands
(l.244 until release A63)

tools/mdj_net.py (the PC client) parses and lists its commands

### net_client.host
(l.245 until release A63)

tools/mdj_net.py end to end (Addendum 41): find/ls/get/put/deploy+restart/shot(PNG)/dmesg/diag against a loopback
mdj_netd; shot --rot 180 turns the picture upright, the plain one's pixels in reverse order (an MDJ-900's fb0 holds the
frame turned 180 degrees: the test player's part B), --rot 90 refused

### checker.box
(l.246 until release A63)

the boot emulator under the box's REAL BusyBox 1.15 ash + applets (Addendum 42, tests/checker_test.sh): stock boot
parity, the MDJ_STOCK hatch as people write it on FAT/NTFS/superfloppy sticks that appear late, an exFAT stick not
waited for in full, rc 42/43, the hand-over note surviving a crash or a watchdog kill, crash loops, the heartbeat
watchdog, the takeover's SIGKILL of a cdmp_next deaf to SIGTERM and its update guard before every kill, the SIGKILL
included (no kill while kobs-ng runs, or while the kernel log's last FB00 line is FB00(1): a (1) file name kobs-ng never
runs for, the 1.5 s after kobs-ng, FB00(1) once the keep-alive is stopped; the guard reads the log's last such line,
once, with a plain dmesg: an earlier update's evicted FB00(1) line leaves no false close; a completed update does not
block; the update path leaves the stock app's stick mounted and drops the RAM player; a real fork of the stock
keep-alive listed first is left alone while the keep-alive lives, so neither a second keep-alive loop nor a second
cdmp_next starts, a try counted only when the guard's first read finds that fork alive: Addendum 58 and its reviews, S3
S18 S22, the third and the fourth; a late keep-alive that is no child of init, stopped by the fallback), the add-on
scenarios in a PID namespace of their own, the override chain, a stick player over the RAM limit, a foreign 254 major,
unwritable logs, nothing left mounted for stock, checker_wrapper.sh reaching stock when the checker dies (parse error,
missing, killed with a player running), the sixth review's: the fallback log after a crash left the stick mounted
read-only, the takeover at the shipped TERM_GRACE and TAKEOVER_WAIT, the ppid parse of names with blanks, no
special-builtin redirection; the seventh's: the fallback log appended, never rewritten (an earlier boot's record kept
byte for byte, two give-ups on one stick), nothing at its 1 MiB cap, no read-write mount and nothing written on a stick
with MDJ_READONLY* (seen at the boot's peek, swapped in later, or on another stick examined), [38]'s precondition read
from the trace and the mount stub's EBUSY model driven directly, the ppid parse of a name holding ') ', the emulator's
commands copied, never linked to host binaries; the eighth's: the keep-alive walk never signals pid 1 (a stand-in init
with cdmp_next_checker in its argv and handlers that log the signals BusyBox init acts on, listed alone by the walk's
fallback before a keep-alive that comes 4 s after the takeover began, and once that is gone beside a decoy whose parent
is not init, then alone; the keep-alive, cdmp_next and the decoy each log the TERM the takeover sends them, so pid 1
never counts as the keep-alive seen and the walk goes on past it: the narrow review's boot-1; not pinned: pid 1 during
an update, which no scenario lists while one runs (a skip moved after the update guard, or one that also counts pid 1 as
the keep-alive killed, passes)), and the fallback log's append claimed only when made: a failed one (the MDJ folder gone
at the read-write mount, with no shell error on the console; a full stick, every write failing, the player log empty)
logged as 'could not append', never 'appended', and one made before any player log exists logged as appended; not
pinned: the player-log half of the append status, a stick that fills during the player log (a status that leaves out the
player log's own write passes every check)

### checker.soak
(l.247 until release A63)

boot soak under the REAL BusyBox (Addendum 42, tests/boot_soak.py): 24 randomised boots end where an independent model
of the policy says

### checker.dash
(l.248 until release A63)

the boot emulator under dash with ONLY the stock BusyBox applet set (the same scenarios; the host's applets copied into
the emulator's own bin directory, never linked)

### stream.host
(l.249 until release A63)

libmad + mdj_mp3: stream_test (window 8/3, 12/4, 60/20) passes

### mad_layers.host

libmad as the player builds it (src/mp3/frame.c and synth.c, changed for the room in the image) decodes Layer III alone:
a Layer I, a Layer II and a free-format frame are refused as recoverable, so the player would play a frame of silence
and go on; half sample rate is not supported; mdj_mp3_open refuses such files. Five of its eight checks fail on the
unchanged libmad. In the tree since release A59 and first run by the gate since A64.

### rq_table.host
(l.250 until release A63)

rq_table_test (Addendum 55): libmad's Layer III requantization table, computed when the program starts instead of
compiled in (32 KB the image had no room for), == the shipped rq_table.dat, all 8207 entries bit for bit, read back from
layer3.c's own table

### crc_table.host
(l.251 until release A63)

crc_table_test: dr_flac's CRC-8 and CRC-16 and libmad's CRC-16 lookup tables, computed when the program starts instead
of compiled in (the image's room), == the tables both shipped (tests/crc_tables.dat), all 768 entries, read back from
the decoders' own arrays

### player.host
(l.253 until release A63)

mdj_player builds (host) and the scripted session self-checks against a sequential decode

### compare.self

The two instruments for a clean-up that should change nothing are tried: they name what differs, and nothing else.
tools/objdiff.py compares two builds of the unit's player piece by piece, each function and each table by its bytes and
by what it points at: of two small programs it names the four pieces that changed, the one that went and the one that
came, and not those that only moved. player/tests/sessions.py lets two players play every scripted session and compares
their sound, log and pictures: a player beside itself is the same, beside itself with MASTER TEMPO on it is not, and a
program that plays nothing is told, beside itself too.

What a clean-up shows with them, it shows by hand: this check runs one session, not all of them. FINDINGS Addendum 108
§3.

### hatch.host
(l.254 until release A63)

hatch_test (Addendum 42): EJECT/SHIFT active-low, TOUCH driver-inverted; SHIFT+EJECT held 3 s hands over on the RELEASE
(never while held), or at 10 s if never released; armed only after both were seen released; MDJ_STOCK* matched as people
write it, ._MDJ_STOCK not

### stick.host
(l.255 until release A63)

stick_test (Addendum 42): the player's walk over the stick's block devices = the checker's: every sd* disk in name
order, partitions in number order, the whole disk only without partitions, udev's node only with sysfs' numbers else our
own, never mtd/loop/mmc

### player.hands_back
(l.256 until release A63)

the player hands the unit back through its REAL input path (sim BUTTONS: raw 43-byte records): SHIFT+EJECT 3.2 s then
released -> 'RELEASE' prompt, exit 42; held 4.5 s and NOT released -> no hand-over yet; never armed -> none; held 10 s
-> exit 42; MDJ_STOCK on the stick -> exit 42

### player.bank_tap
(l.257 until release A63)

hot cue bank vs the hatch (Addendum 51): none of the SHIFT+EJECT sessions above flipped the bank (SHIFT was used), a
bare 120 ms SHIFT tap does, a 2 s hold does not, a tap before SHIFT was ever seen released does not (armed like the
hatch), a 4 ms glitch does not, and the hatch session run as an MDJ-900 still exits 42 without a flip

### slip.sim
(l.258 until release A63)

SLIP PAUSE (Addendum 52, tests/testdata/sim_slip.txt + tests/slip_check.py): PLAY in slip mode holds the position while
the shadow runs on; a hot cue pressed meanwhile plays, and with its release the pause is over: the track plays on, where
it would have been (release A65, as on a CDJ: Addendum 107 §3d); PLAY pauses so once more, and PLAY again lands ~2.4 s
further on, playing

### transport.sim
(l.259 until release A63)

test player 4's deck fixes through the sim (FINDINGS Addendum 75; tests/testdata/sim_transport.txt +
tests/transport_check.py, --unit 0x0d, the synthetic track): CUE held then PLAY plays on, by the sim's events and by the
panel's ladders (the record that presses PLAY lets CUE go, and PLAY is handled first); SLIP on, a hot cue held 0.5 s on
a paused deck plays on from the cue, and a hand 1 s on the paused platter leaves it where it was; KEYLOCK pressed twice
logs 'keylock: MASTER TEMPO on', then 'off'; the jog on a paused deck, one record of +384 counts through the real decode
and input handler, moves the paused playhead 7939 frames (1.8 s a turn of 3840), +-1, and CUE sets the cue there; AUTO
LOOP 4 and 1/8 beat pressed 0.4 beat before their in-point are played into frame for frame, the 1/8 kept and looped;
KEYLOCK off while playing lands exactly on the frame being heard (50 ms before, the clock 5 ms or more ahead of it: the
stretcher in the path), and the sound goes on from it, the track frame for frame against its sequential decode
('$W/ref.raw', leg 228's) — the landing itself (Sander's decision of 2026-11-21, DECISIONS Q132, FINDINGS Addendum 76
§10) in place of the WSOLA-era bound of 5-70 ms on the clock's lead, which SoundTouch's look-ahead, 73.9 ms there,
passed; not pinned here: at 0 % the stretcher's nominal read position is the frame heard, so a landing by it passes
(keylock_test [4] and deck_test [21] check the exact landing at other tempos)

### transport.sim_all
(l.260 until release A63)

transport_check.py ran all its checks on that session (test player 4, FINDINGS Addendum 75): fourteen, every one passed
(Build A's five, the jog on a paused deck and its CUE, the two early AUTO LOOPs, KEYLOCK off while playing, the landing
on the frame being heard and the sound going on from it since Sander's decision of 2026-11-21, DECISIONS Q132; since
test player 5, FINDINGS Addendum 76 §2 and §3, three more, ten before: the plain pause in CDJ mode, the SLIP PAUSE in
VINYL mode, the loop set on a plain pause slipping from PLAY; and since §19 a fourth, thirteen before: PLAY in phase
with SYNC carrying the slip that PLAY started)

### transport.sim_slip
(l.261 until release A63)

test player 5's slip changes through the sim (FINDINGS Addendum 76 §2, §3; sim_transport.txt + transport_check.py as the
leg above runs them, its four new checks): by the panel's buttons, CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a
plain pause, standing 1 s with its shadow, PLAY playing on from there frame for frame (DECISIONS Q116); VINYL mode
again: the SLIP PAUSE as before, PLAY landing exactly the frames rendered since the pause on; a 1-beat loop set on a
plain pause, PLAY, 1.5 s round the loop, LOOP EXIT: exactly the frames rendered since the PLAY on (DECISIONS Q121); and
since §19 a fourth: SYNC on to the sim's player 2 (128 BPM, master) on a plain pause, a 1-beat loop set on it, PLAY:
app_sync_start moves the playhead into phase (0.23 beat) and the background of the slip that PLAY started with it
(mdj_deck_seek_in_phase, app_sync_start in app_sync.h), so that LOOP EXIT 1.5 s later lands where the track, started in
phase, would have been: in phase with player 2 (the call put back to mdj_deck_seek: the background left on the paused
position, the landing 0.28 beat out); Build A's reading of Q121 for a synced deck, which Addendum 76 §3 put to Sander

### player.fails_fast
(l.262 until release A63)

the device path fails FAST when it cannot drive the hardware (Addendum 42): exit 43 naming what is missing, the
heartbeat file gone at exit, and --tty0 (a file this leg owns, never the host's /dev/tty0) untouched, with no
console-disarm attempt, because fb0 did not open (sixth review input-2) (MDJ_SYSBLOCK: the host's own disks are never
looked at)

### player.single_open
(l.263 until release A63)

/dev/keyb and /dev/vfd are opened ONCE each (reviewer finding B1: every cdmp_drv device is single-open); with keyb held
elsewhere it exits 43 naming EBUSY; while this device-path run lasts, no open/fopen/creat of a NAND or memory device
happens, by any path spelling, symlink or device number, and nothing is opened for writing under /proc or /sys, the
kernel's fuse interface included (tests/single_open_test.sh + shim, whose own refusals are tested first; the brick audit
covers the code as a whole)

### player.start_order
(l.264 until release A63)

the device path's start, in order (Addendum 58 review F9, F29, F30, G1, G4; tests/devstart_test.py with devstart_shim.c
standing in for /dev/keyb, fb0 and tty0): /dev/keyb opened, the crash handler installed and the outputs muted before
anything reads the stick (a crash while the stick is parsed mutes; an MDJ_STOCK start mutes, exits 42 and draws
nothing), the console's two escapes before the stick too, the pan to fb0 only after the start hand-over check (G1:
neither a crash in the stick's parse nor an MDJ_STOCK start pans); memory devices given as --keyb, --vfd, --tty0, --pcm,
--jog, MDJ_HANDOVER or the sim's --sim OUT refused by number, nothing written to them; the sim's screenshots under
--shots judged the same way; app_shutdown's own mute after the mount pinned by the exits 42 and 43 (second review S11);
the screen's way round (FINDINGS Addendum 60): the refusal screen MDJ_DIAG draws reaches fb0 as drawn on unit type 0x01
and turned 180 degrees on 0x0d, its pixels in reverse order; the two buffers (Addendum 74, SAFETY D8; the shim standing
in for the panel driver's node): never opened at an MDJ_STOCK start or a crash in the stick's parse, opened once after
the start hand-over check (O_RDWR|O_CLOEXEC), one flip, at least 100 ms, one mapping of 0x3FC00 at offset 0, no pan; the
refusal screen drawn into the driver's buffer, turned on 0x0d, the very bytes the copy puts in fb0; at the exit 43
copied into fb0 and flipped, then unmapped and closed; a node of another number refused unflipped and unmapped, the copy
and its pan as before; since test player 5 the panel's refresh measured once (DECISIONS Q130; the shim answering
FBIO_WAITFORVSYNC as the stock kernel does): no fb ioctl but the two GETs and exactly 12 waits on fb0, each with a
pointer to 0, after the mapping and before the first frame's flip, none in the copy, the log's line saying what was
measured (taken: every 19.1x ms, drawn again 21.1 ms after each flip; since test player 5.1, FINDINGS Addendum 77, by
Sander's rule, DECISIONS Q136: at most 2 ms apart and all within 15-25 ms, the boot stream's figure beside it as a
sanity check; or, on a busy host, more than 2 ms apart); the shim's edges every 18,680 us, the first unit's measured
refresh, taken (drawn again 20.6-20.7 ms after each flip), and every 31,860 us, which the rule took before, not taken
(not within 15-25 ms), 12 waits each; and with every wait timing out exactly one wait, the log saying so, the frames as
before (no mount is done, the host's disks never looked at)

### src.host
(l.265 until release A63)

src_test (Addendum 36): WAV/AIFF readers on a written matrix (8/16/24/32-bit, float32, mono, LE/BE, AIFF-C sowt,
EXTENSIBLE), exact seeks, offline/reopen; FLAC + 24-bit AIFF decode bit-exactly to the WAV of the same audio, 300 exact
seeks without a seek table

### src.rate_cap
(l.266 until release A63)

src_test (Addendum 54): the sample-rate cap — 192 and 176.4 kHz play, 384 / 352.8 kHz and a damaged 4 GHz rate field are
refused at open, mdj_src_rate_of reads the rate before the player unloads the playing track; the MP3 frame index is
sized to the frames (a VBR file grown past its estimate and trimmed, every offset right, a seek to the very end reads
nothing past it; a damaged Xing count does not size the first block; the test files carry 1.8 KB of index instead of 49
KB)

### src.asan
(l.267 until release A63)

src_test under ASan+UBSan (Addendum 54 review, finding 1: the trimmed MP3 index has no entry past the last frame — a
seek to the very end read one; the rate cap and the index growth with every check on)

### player.session2
(l.268 until release A63)

second session (reverse, beat jump, beat loop sizes, settings persist + reload)

### cuewrite.sim
(l.269 until release A63)

cue write-back session: MEM/MEMDEL/hot loop written to the ANLZ copies (debounced + on unload)

### cuewrite.partial_list
(l.270 until release A63)

a track whose cue list the player holds only in part is not written back (Addendum 58: the deck holds 32 memory cues,
and a write-back rebuilt the list from the deck and deleted the rest; cues_test --overcap gives the synthetic track 40):
no write, both files byte-identical, the load says why and the edit's toast says so

### cuewrite.damaged
(l.271 until release A63)

a track whose ANLZ file does not tile is not written back, and the edit's toast says so: FILE DAMAGED, not LIST TOO BIG
(Addendum 58 review finding F15; cues_test --notwhole makes the synthetic EXT's last tag run past the file): no write,
both files byte-identical, the load says why

### cuewrite.cdj
(since release A65)

A track into which a CDJ has saved a cue, over the list that this player wrote without links up to release A64: the CDJ's
list names one entry, three of ours lie dead behind it, and the .EXT still has all (the CDJ's own bytes, tests/cdj_cues.h;
FINDINGS Addendum 109). The player loads it and a memory cue is stored (tests/testdata/sim_cuewrite_cdj.txt): one write, and
then all six memory points are in the .DAT, linked, with nothing dead behind them, and the pair can be written again. The
bytes are looked at in cues_test [21] (`cues.host`). Here it is the loader: it has to read the .EXT's points first, or it
refuses these files

### cuewrite.hot_d_to_h
(since release A65)

A track with hot cues A to H as this player saved them up to release A64, all in the .DAT, where a CDJ takes A to C alone
(FINDINGS Addendum 109; cues_test --hot makes its files, tests/cdj_cues.h has their bytes). Hot cue A is stored anew
(tests/testdata/sim_cuewrite_hot.txt): one write, and then the .DAT has A to C, the .EXT's old list D to H, and its new one all
eight

### cuewrite.no_ext
(since release A65)

The same track without its .EXT, and with a byte of its own in the entry of hot cue D. There is no other place for D to H than
the .DAT: the same key makes one write, all eight are in it still, D with that byte, and no .EXT is made. The loader and the save
each have to know that the track has none

### cuewrite.heals
(since release A65)

Three tracks whose cue lists a CDJ does not read, or not all of: one into which a CDJ has saved over the list that this player
wrote without links up to release A64; one with hot cues D to H in the .DAT; and one like the first, whose .DAT that CDJ then has
refused, and on which a hot cue was stored and deleted again, so that the .EXT has none of that letter (cues_test --cdj and --hot
make their files, tests/cdj_cues.h; FINDINGS Addendum 109). They are loaded, and no key is pressed
(tests/testdata/sim_cuewrite_load.txt). With write-back off nothing is written, and nothing said. With it on there is one write of
the player's own, which the log says; then all five memory points are linked, for which the .EXT is let be, D to H are in the
.EXT, and the hot cue is in both files. Loaded again, nothing is written, and both files stay as they are (DECISIONS W74). And D to
H of a long track, whose .EXT has 500 KB, are left to the DJ's next save

### cuewrite.heals_quietly
(since release A65)

The first of the three, where its files cannot be written (a folder stands in the temp file's place): three tries, the files as
they were, and not a word on the screen, for the DJ has set nothing. At 25 s he stores a memory cue
(tests/testdata/sim_cuewrite_load_fails.txt): that has three tries of its own, and then he reads USB WRITE ERROR: CUES NOT SAVED.
And where the stick is pulled before the lists are put right, and comes back with MDJ_READONLY on it: they stay as they are,
without a word; the DJ's own first hot cue after that has CUES NOT SAVED: WRITE-BACK OFF, once (sim_cuewrite_load_readonly.txt)

### cuewrite.heals_alone
(since release A65)

A stick that has no room for a long track's .EXT (no file may be longer than 64 KB here): the player's three tries to put its hot
cues D to H right fail, and old lists stay as they are until the stick is put in again. Nothing else changes for the DJ: the hot cue
that he sets on the next track is saved at the first try, and nothing about it is on the screen. With the stick put in again the
lists of a third track are put right (tests/testdata/sim_cuewrite_load_alone.txt). Until the review of FINDINGS Addendum 109 the
failed healing turned saving off for the whole stick

### cuewrite.heals_waits
(since release A65)

A stick of twelve tracks whose cue lists are all such old ones (tests/synth_stick.py; its last track lasts 90 s). The first is
loaded, and after a second the last (tests/testdata/sim_cuewrite_load_waits.txt). Nothing is written for the first, for the DJ
waits for the next track: its lists are left for another time. For the last there is one write, and it comes behind a mark in the
log at 3.1 s, when the decoder has its window full (without the wait it comes before it): until then the decoder reads the stick
without a pause, and a save would hold the screen three times as long on a slow one. Then that track is loaded once more, right
now, behind an old one, and a hot cue is set at once: the only write is the hot cue's, and it does not wait for the decoder (it
comes before a second mark, at 8.3 s)

### cuewrite.same_file
(l.272 until release A63)

a DAT and EXT path that name one file get no write-back (Addendum 58 sixth review stick-5: a pdb ANLZ path not ending in
'.DAT' made both pair entries the same file, written twice; counted as damaged at load): the synthetic DAT given as both
files, a MEMORY press (sim_cues.txt) — the load says 'the DAT and EXT name one file', write-back off, no write, the file
byte-identical

### jog.sim
(l.273 until release A63)

jog display in the sim: HT1621 frames written, audio identical to the run without it

### mdj500.sim
(l.274 until release A63)

MDJ-500 profile in the sim (--unit 0x15 and 0x11): 4 pads (pad F ignored), no jog-display frames, screen renders

### cues.asan
(l.275 until release A63)

cues_test under ASan+UBSan

### player.asan
(l.276 until release A63)

deck/stream/player under ASan+UBSan (libmad with -fwrapv)

The player alone since release A65, on the made-up track of tests/testdata. About thirty sessions play with this build, and
they needed the owner's export only because the deck's test, which takes his analysis file, stood in this check too: that is
`deck.asan` now. The commands are the ones that stood here, each once.

### deck.asan

The deck's test, with the owner's analysis file, and the stream's under ASan+UBSan, with libmad's objects of `player.asan`.
A part of that check until release A65.

### mysetting.host
(l.277 until release A63)

mysetting_test: rekordbox My Settings files (rekordcrate reference export) parse field-exact, CRC-16/XMODEM rejects
corruption, the writer reproduces them byte for byte, key names classic<->alphanumeric

## 6. real rekordbox export (MDJ_REAL=dir with the three tracks' .mp3/.DAT/.EXT/.2EX as tests/real_dir.py lays them out, found by tests/real_tracks.py: A, B and C, the export's rows 134, 522 and 78; a46[_m].jpg, a179[_m].jpg, stick/)

### axis.real
(l.283 until release A63)

axis_test: the player's MP3 time axis == rekordbox's on cases A, B and D (|lag| <= 2 ms, r >= 0.8)

### mp3seek.real
(l.284 until release A63)

mp3seek_test: 300 random seeks bit-exact on the 3 real files (VBR with tiny silent frames included)

### stream.real
(l.285 until release A63)

stream_test on the real VBR file (window 12/4)

### player.real
(l.286 until release A63)

real session (cue, hot loop, 3-band, far seek, scratch, master tempo) self-checks on the real VBR track; <= 2 underruns
(and since test player 6f2 no silent stop's hold, DECISIONS Q215)

### ui.three_band
(l.287 until release A63)

ui_test: 3-band waveform (PWV7/PWV6/PWVC) from the real .2EX renders

### cues.real
(l.288 until release A63)

cues_test on the three real tracks: every cue run rewritten byte for byte, track B's PCPT tails included (Addendum 58:
rekordbox writes the cue and loop-end frames and MP3 byte offsets there for a VBR file, and the rewrite zeroed them)

### library.sim
(l.290 until release A63)

library session on the stick layout: LOAD 522 / LOAD 134 resolve title, artist, artwork and ANLZ+.2EX from the pdb rows
(the title and artist of each the export's, pinned: tests/libpin.py) (at most the far SEEK's one underrun over both
tracks; since test player 6f2 no silent stop's hold)

### library.no_playlists
(l.291 until release A63)

an export with tracks and no playlists (Addendum 55 review finding 1; lib_test --no-playlists writes the stick's export
with its playlist tables hidden; tests/testdata/sim_noplaylists.txt) under ASan+UBSan: the playlist view is empty,
BROWSE there opens nothing at any row (it read the freed playlist table through NULL: a crash on the unit), track A then
loads and plays

### settings.stick
(l.292 until release A63)

settings persist on the stick (MDJ/mdj_settings.txt, 40 keys: prolink, player_number and sync_trim_us since Addendum
55): the library session's WAVE toggles end at wave=0 and a second run loads the file; MDJ_READONLY blocks the write

### bank.sim
(l.293 until release A63)

hot cue bank (Addendum 51) as an MDJ-900 (--unit 0x05) on the stick layout: a bare SHIFT tap -> the four buttons drive
E-H, SHIFT+EJECT does not flip, a second tap flips back; E and F set in the second bank; button 5 does not exist; three screens

### mysettings.sim
(l.294 until release A63)

My Settings sim: PIONEER/MYSETTING*.DAT on the stick load at mount, AUTO CUE parks at the first sound,
SHIFT+MENU/MYSETTINGS reloads; the settings file that the player writes then is tests/testdata/settings/mysettings.txt
byte for byte, each setting as rekordbox's files have it, and those files are as they were (until release A65 the
simulator wrote My Settings back instead, and those were compared); no window underrun, and since test player 6f2 no
silent stop's hold

### beatsync.sim
(l.295 until release A63)

BEAT SYNC session over Pro DJ Link (Addenda 53, 55; tests/testdata/sim_sync.txt + tests/sync_check.py) on the stick
layout: track A (row 134: 122 BPM, Fm) SYNCs to the sim's player 2 (a CDJ as far as the sync goes: its status, a beat
packet at each of its beats, the handoff answers) playing 128 BPM — SYNC skips onto its beat, half a beat at most, and
is in at the next look with no bend (release A65, DECISIONS Q309), PLAY after a pause in phase: it waits for the beat
half a beat at most, or starts so much further on (Q312; also with the key shift on: from the HEARD position, as far
ahead as the output buffer takes to play it out), KEY SYNC +4 from player 2's key, and -1 as soon as that one has a
track in another key, the fader parked while synced and
taken over after SYNC off, MASTER by request (its yield, our takeover, it lets go), MASTER released and SYNC asking
player 2 to be master, the handover at its track's end at exactly the matched tempo (not the fader's) until the fader
passes through it, MASTER released with SYNC lit, the master's half-beat jump slid in by an even 11.7 % for 2.0 s, SYNC
off then MASTER keeping the parked tempo exactly, player 2 asking for master (we yield, free at our tempo), a mixer's
sync controls 10/01/20, a silent master still followed after 7 s and replaced after 8; our beat packets on our grid,
every one sent (none lost while playing: second review), all of it with the sim's output buffer (the output clock,
mdj_outclock.h: each period heard behind a full buffer of the device's 4 x 256); our status decoding to itself

### beats.in_loops
(l.296 until release A63)

our beat packets inside loops (Addendum 55 review finding 5; tests/testdata/sim_loopbeats.txt + tests/loopbeat_check.py)
on the stick layout: a 2-beat loop sends its two beats in turn (not the grid beat past its end, never reached), a 1-beat
loop pressed before its beat sends its beat from when the playhead reaches it (played into since test player 4, FINDINGS
Addendum 75 §12, which re-timed the session's later events: pulled onto before), a half-, quarter-, eighth-, sixteenth-
and thirty-second-beat loop its beat a whole beat apart (second review: the shorter ones sent it 3/4 of a beat apart), a
2-beat loop held 30 s no beat twice, every beat sent from inside the loop, judged on the beats that went out; straight
playing one beat apart, counting

### beats.loop_pull
(l.297 until release A63)

a loop pulling the playhead onto its in-point inside a render, and the beat there sent (Addendum 55's second review,
finding 1: the device recorded that period from where the playhead had been, and the in-point's beat never went out;
test player 4, FINDINGS Addendum 75 §17: tests/testdata/sim_looppull.txt + tests/looppull_check.py, MDJ_SIM_BLOCKS) on
the stick layout: in a 4-beat and then a 1-beat loop on track A's first beat, BEAT JUMP -1 (with QUANTIZE off since
release A65: on, it waits for the beat) puts the playhead a beat back, which the loop cannot follow, and the render
pulls it onto the in-point — the session must reach that pull (the playhead on the in-point from the first period after
the jump: the loop-beat session no longer pulls since test player 4, §12, and its re-timing lost the pull unnoticed),
the output clock must record that period from the in-point, and the in-point's beat must go out as the period is heard
(from 1.05 ms before to 1.55 ms after), then the loop's beats a beat apart from inside it; with the record's fix
reverted the in-point's beat is lost at both jumps (a phantom beat 0 goes out instead)

### beats.stalls
(l.298 until release A63)

the skipped beat (Addendum 56 §5; Addendum 58 and its review, F5 F17 F35; tests/testdata/sim_stalls.txt +
tests/stall_check.py) on the stick layout, each beat held to when the sim's own model hears it (the output clock's
records, MDJ_SIM_BLOCKS: not a beat's own send time), the sim's beat thread taking the player's posts from the mailbox
by the thread's own claim: the estimate pushed past pending beats — STALL (the player's main loop and audio stop, then
the audio catches up, the estimate jumping a block, 11.6 ms, a write: run #11's session) and JITTER (one estimate 1.1 to
4.5 ms ahead), seven STALLs and nine JITTERs (six of each at least: Addendum 58's check wanted 3 sent at once and 6
superseded, its session had 5 and 8) — each aimed at a beat by tests/stall_gen.py: a beat the estimate moved past by at
most 5 ms is held and goes at its time (Addendum 58 sent it at once, 1.8 ms early, or dropped it from 2 ms on), one it
jumped past by more is dropped and counted (superseded); none sent more than 1.05 ms early (the sim's millisecond clock)
or 1.55 ms late, none lost uncounted (before Addendum 58: lost uncounted, or held to its stale time and sent up to 35 ms
late)

### beats.stalls_say
(l.299 until release A63)

each superseded beat says why (FINDINGS Addendum 60: the first unit superseded 20 beats, alone on the network): in that
session every 'superseded unsent' line is followed at once by its own beat's line — how long before the pass that
dropped it it was last posted, the pass before that one, and the clock that timed it (the output clock: the sim always
publishes one) — six at least

### beats.stalls_loops
(l.300 until release A63)

the skipped beat in loops (Addendum 58 review F18, F34; tests/testdata/sim_stalls_loop.txt + tests/stall_check.py) on
the stick layout, against the model's truth: in a 2-beat loop the wrap overtakes its last beat, whose successor is the
loop's first, and in a half-beat loop the beat follows itself half a beat on (not the nominal beat on) — six STALLs
aimed at them are dropped and counted, six JITTERs up to 4.5 ms held and sent on time (Addendum 58 lost beat 7
uncounted, sent it 11 ms late, and sent the half-beat loop's beat 34 ms late)

### beats.stall_rate
(l.301 until release A63)

a stall with a rate change inside its window (Addendum 58 fourth review player4-1; tests/testdata/sim_stalls_rate1.txt,
a fader step, and sim_stalls_rate2.txt, a jog nudge, master tempo off; tests/stall_check.py --rate) on the stick layout:
the beat the stall overtook is superseded and counted, as without the change (the third review's stretch-0 rate check
took the step or the nudge for the stretcher's transient, left the beat unjudged and sent it as late as the stall); and
the rate does change in that window: since release A59 (FINDINGS Addendum 82 §2: the independent check of test player
6b's fix ran the leg with a nudge that bent nothing, and it passed, as stall_check.py counts the script's lines) the
trace's blocks between the stall's start (2728 ms) and its beat (2785 ms) show the rate at least 1 % off 1x

### beats.trim_3000
(l.302 until release A63)

a sync_trim_us of 3000 (Addendum 58 review F4; tests/testdata/sim_trim.txt + tests/stall_check.py --trim, the settings
key BRINGUP §6b sets): each beat held to when it is heard, the trim included — the walk goes by the DAC and passes a
beat the trim's time before it is heard: the beat is kept and goes at its time, never at once (Addendum 58 sent it up to
3.5 ms early) — and so is one the estimate moved 6.5 ms past, more than the hold, before it is heard (eight jitters);
the tempo stepping between +16 and -16 % while beats are pending; none lost, none superseded

### beats.trim_8000
(l.303 until release A63)

the same at sync_trim_us=8000 (Addendum 58 review F4): Addendum 58 sent most beats at once, up to 8 ms early, and
Addendum 57's rule lost about a quarter of them uncounted (15 of the 58 beats it posted on this session; it ignores the
session's JITTER lines); and 5 or more beats posted again as the tempo stepped, then passed by the walk before they were
heard (TSan run #12's beat 14), each kept and sent as it is heard

### beats.key_steps_3000
(l.304 until release A63)

a sync_trim_us of 3000 with key blips aimed at beats, at the device's pass rate (Addendum 58 second review S2: a beat
whose successor showed past a stretcher seam was judged at that stretch's transient rate and dropped as superseded
although it was on time; test player 5's scenario, Sander's decision of 2026-11-21, DECISIONS Q133, FINDINGS Addendum 76
§11: with the SoundTouch keylock a key step leaves no seam, and the session before, the key stepped every 300 ms with
master tempo on, reached the rule no more; now KEYSHIFT +7 switched on with master tempo off and back to 0 70 ms later,
inside the stretcher's first sequence, lands the clock on the frame heard 34.7 ms ahead of the output clock's estimate,
a seam, placed by tests/stall_gen.py kssteps so that the first pass after the DAC passes a beat sees it queued; all 15
aimed beats must be left unjudged, the trace's 'not judged' lines (2 before, beats 39 and 50; the third review: the leg
counted none of them); tests/testdata/sim_kssteps.txt, MDJ_SIM_PERIOD=96, stall_check.py --trim): none superseded, every
beat at its trimmed heard time

### beats.key_steps_20000
(l.305 until release A63)

the same at sync_trim_us=20000, at the device's pass rate and at the gate's (Addendum 58 third review rest-2: once the
seam's transient period reached the DAC, stretch 0 had that rate, the pending beat was judged at it, and from about 18
ms of trim beat 50 was dropped as superseded although on time; the check now leaves a beat unjudged when stretch 0's
rate is 1/16 or more off the tempo with the stretcher in the render path; test player 5's scenario, DECISIONS Q133,
FINDINGS Addendum 76 §11: the blips' seams move the estimate 34.7 ms, past this trim too, and last MASTER TEMPO on at
key 0 with KEYSHIFT +6 before the stretcher's first splice, from which the input rendered before the step plays at 0.71
of the track's rate, a period 1/16 or more off the tempo reaching the DAC 715 frames after beat 50: judged at it, beat
50 is dropped as superseded although on time): none superseded, every beat at its trimmed heard time, the 15 aimed beats
not judged at 2.2 ms passes (the seam kind: the trace says a beat's first keep only, so rest-2's keep of beat 50 is not
counted; 2 before), and at the gate's 11.6 ms passes none superseded, every beat on time

### beats.tempo_steps
(l.306 until release A63)

master tempo on, key shift 0, the fader stepping 0/+8 % every 300 ms, at the device's pass rate (Addendum 58 fifth
review player5-4: the stretch-0 band's two arms (master tempo, key shift) were each unpinned — a build keeping only
key_shift passed every beat leg; this pins the master-tempo arm): tests/testdata/sim_mtpitch8.txt, MDJ_SIM_PERIOD=96,
sync_trim_us=20000, stall_check.py --trim: none superseded, every beat at its trimmed heard time (a build whose band
reads key_shift alone supersedes beat 10, on time)

### beats.key_steps_mt_off
(l.307 until release A63)

master tempo off, the key shifted ±1/±2 every 300 ms, at the gate's pass rate (Addendum 58 review whole-4: the stretch-0
band's key_shift arm was unpinned by a clean leg; this pins it): tests/testdata/sim_ksmtoff.txt, sync_trim_us=20000,
stall_check.py --trim --seams 0 --early 1: none superseded, none lost, every beat at its trimmed heard time but one,
sent early by at most 2 ms (beat 55, 1.2 ms early, the older §1.7 residual: --early 1 counts only a beat sent 1.05-2 ms
early; one sent late or earlier fails as without it, Addendum 58 seventh review gate-5) — a build whose band reads
master_tempo alone supersedes 5 on-time beats (3, 14, 25, 36, 47)

### beats.seams
(l.308 until release A63)

seams of the output clock with the trim at its limit (the check of Addendum 58 review's fixes, F4; test player 5's
scenario, Sander's decision of 2026-11-21, DECISIONS Q133, FINDINGS Addendum 76 §11; tests/testdata/sim_seams.txt,
placed by tests/stall_gen.py seams, + tests/stall_check.py --trim --seams): sync_trim_us=20000, master tempo off, a blip
of KEYSHIFT -3 for 46 ms before each beat it can be aimed at — the stretcher afresh, its first sequence played frame for
frame, KEYSHIFT 0 landing the clock on the frame heard 7.4 ms behind the output clock's estimate: a seam (the period
after it more than 2 frames off the one before, no jump), a stretch of the output clock of its own, queued when the
first pass after the DAC passes the beat: a beat the walk passes before it is heard, whose successor shows past a seam,
is judged as in the first stretch, kept and sent as it is heard, all 55 aimed (15 or more before, with the session
before test player 5, KEYSHIFT -3 with the fader stepping every 36 ms, whose seams were the WSOLA-era book-keeping's:
the rule looked in the first stretch only and cancelled them uncounted, 23 of 59 lost)

### beatsync.trim_limit
(l.309 until release A63)

the BEAT SYNC session with sync_trim_us=20000, the setting's limit (the check of Addendum 58 review's fixes, F4;
tests/testdata/sim_sync.txt + tests/sync_check.py): with KEY SYNC's and KEY SHIFT's seams, every beat sent while
playing, each once, every packet's next beat the grid's — the first stretch's rule lost beat 49 (its successor past a
seam), and a jump onto a beat at a seam took mdj_grid_prev_beat's phantom 9 frames before beat 22 (the beat extrapolated
at the entry's tempo) and sent it as beat 21 again, next beat 0 ms, beat 22 never

### beats.claim
(l.310 until release A63)

the beat thread between the main loop's decision and its post (Addendum 58 review F17 and the check of its fixes;
tests/testdata/sim_claim.txt + tests/stall_check.py --claim) on the stick layout, with MDJ_SIM_PERIOD=96 (the main loop
every 2.2 ms, as on the device): the sim's beat thread takes the player's posts from the mailbox by the thread's own
claim, and POSTLATE lands the pass's post after the thread sent the pending beat — a beat dropped then is not counted as
superseded (it was), one held on the pass before stays counted as held (its count was taken back), one posted again is
not posted again (posted then cancelled, a copy due at once went too: the order is now a cancel first, the copy only if
the beat had not gone); SLOWPASS puts the pass's decision after the beat went — the clock read again, it is not judged
(on the pass's start it was, held); every beat once, on time, four of each

### beatsync.stalls
(l.311 until release A63)

the phase control under the same stalls, a characterisation (Addendum 58; its review, F35: no fix changes the phase
control, and the leg passes on the posting rules before them; tests/testdata/sim_stalls_sync.txt, stall_check.py
--sync): following the sim's player 2, stalls of 58 to 139 ms: the error the catch-up shows (it is not in the audio)
unlocks the deck for at most 250 ms, the pitch stays inside the 1.6 % band

### ladder.sim
(l.312 until release A63)

the buttons as ladders in the player (Addendum 58; tests/testdata/sim_ladder.txt, --unit 0x05 --save-cues, raw
records through the real decode and input handler): 3 s of idle records with a track playing press nothing, HOT1
(bank 0 at 1835) calls track A's hot cue A, HOT4 (bank 0 at 1065) stores hot cue D: one cue write; a button the
defaults do not name does nothing — exactly 4 key edges (review F25: the new defaults decoded as bits give 16,
Addendum 57's own word:bit map 32 and no cue write; from Addendum 58's zeroed start state, as reviewed, 26 and 70,
ten and 38 keys held from the first idle record: F36)

### keymap.sim
(l.313 until release A63)

MDJ_KEYMAP.txt in the player (Addendum 58 review F6, F22, F36; tests/testdata/sim_keymap.txt, --unit 0x05: the unit
type's defaults applied after the stick's file, as the device does): a file as Notepad saves it (a UTF-8 BOM, CRLF) maps
CUE=B0:0 on its line 1 and unmaps LOOP_IN with a tab and a comment after the '-' — LOOP IN's position presses nothing
(the MDJ-900's default came back after the file), the first idle record gives CUE no edge (the state before it was
zeroed: bank 0 at ADC 0, CUE's position); a value with trailing junk and an LED bit out of range are logged with their
line numbers, the LED line in range applied — exactly CUE and HOT1 down and up

### keymap.rotate
(l.314 until release A63)

ROTATE= in MDJ_KEYMAP.txt (FINDINGS Addendum 60: the screen's way round over the unit type's default, mdj_fb.h), read
and logged like the other lines: ROTATE = 180 with blanks round the '=' applied, ROTATE=90 and ROTATE=180x refused with
their line numbers, 1 override

### mdj900.sim
(l.315 until release A63)

the MDJ-900's buttons in the player (test player part B; tests/testdata/sim_900.txt + tests/mdj900_check.py, --unit 0x05
--save-cues on the stick layout with no MDJ_KEYMAP.txt, raw ladder records through the real decode and input handler;
two files linked into the stick's copy by the checker's --prepare: row 683's audio, the title before track A, to track
C's MP3, and row 523's, a playlist's, to tests/testdata/synth_src.flac): every key edge as the scenario says — the
panel's buttons plain, the SHIFT layer taken when a button goes down and kept while it is held, USB and LINK their keys
(test player 6i, FINDINGS Addendum 96 §1: LINK with no other player on the network says so, USB back to the own stick),
nothing for SETTINGS, MIDI, BPM TAP or the SHIFT labels without a function (TEXT, SEARCH WINDOW, BPM MODE, LOCK); SEARCH
4x while held, back and forward, paused too (on a paused deck from 300 ms held since test player 5, FINDINGS Addendum 76
§4, DECISIONS Q118, and a tap there one step of 294 frames, 1/150 s, forward and back, the step at a held press and the
scan from the first block 300 ms on: on purpose, as the decision said; since test player 6g's fix round, DECISIONS Q249,
the first tap, on the cue point the back cue left (the track's first frame there), starts the pause loop there with P
unchanged, the held press forward a step on and the scan, then, since its second fix round (its fresh check's L3), the
tap back one step back from where the scan left P: before, the tap back came first, at the track's first frame, where
the step is clamped, so a back tap that did nothing passed); PITCH BEND 4 % while held; REV a switch (test player 4,
FINDINGS Addendum 75: until then while held), one press backwards, the next forwards, and with SLIP on (its button) the
second landing where the track would have been; AUTO LOOP 2/4/8/16 and with SHIFT 1/8 to 1 beat, exactly that many beats
from a beat of the grid, the same button again exiting; /2, X2; LOOP ROLL a loop of the BEAT LOOP size with slip,
landing where the track would have been; SYNC, MASTER, TIME, WAVE, QUANTIZE, AUTO CUE (a toast), RANGE in the trace and
the settings file; TRACK SEARCH: the track's start beyond 3 s, the title before within 3 s (loaded, playing on), the
next (an .m4a, passed over with the 49 titles after it that this stick does not have, the playing track kept: release
A64), a playlist's own order twice, while the browser shows another list; SHIFT+HOT CUE deleting the cue as before (one
cue write); the hot cue bank flipped by a bare SHIFT tap only, never after SHIFT with a button; test player C: RANGE
says so (toast TEMPO RANGE ±16%)

### mdj900.first_unit
(l.316 until release A63)

the same session with the MDJ_KEYMAP.txt of the first unit (FINDINGS Addendum 60 §4: PLAY=B2:2, CUE=B0:8,
BROWSE_PUSH=B1:531, BACK=B1:1308, DIR_REVERSE=B0:815), as an MDJ-900 of type 0x0d: 5 overrides, no keymap line logged
(no overlap, no refusal), and the same checks (the file's keys where it says, the SHIFT layer the panel's, SHIFT+BACK
nothing)

### mdj900.directions
(l.317 until release A63)

BROWSE_DIR= and JOG_DIR= in MDJ_KEYMAP.txt (test player part B; tests/testdata/sim_dirs.txt and sim_dirs_rev.txt, --unit
0x0d, DELTAS records — and since test player 6b the jog's PUSH, read every 1 ms, a turn the new nudge bends — through
the real decode and input handler): with BROWSE_DIR=1 and JOG_DIR=-1 (2 overrides; test player C: on the MDJ-900 BROWSE
is reversed by default, so BROWSE_DIR=1 is the line that turns it the other way, where part B's file had -1) the session
sounds and looks (the browser's shot) exactly as the same session with every turn the other way does without the file,
and differs from its own run without it

### rotary.sim
(l.318 until release A63)

the BROWSE knob's false counts dropped through the real input path (test player 4, FINDINGS Addendum 75;
tests/testdata/sim_rotary.txt and sim_rotary_clean.txt, --unit 0x0d, DELTAS records through the real decode and input
handler, the MDJ-900's BROWSE_DIR -1): a fast right turn of 25 counts with bursts of +5 the other way after every third
(1 ms after it, the first 20 ms after it) leaves the browser exactly where the same turn without them does, which the
turn moved

### mdj900.asan
(l.319 until release A63)

the MDJ-900's buttons and the direction lines under ASan+UBSan with leak checks (test player part B:
tests/testdata/sim_900.txt + tests/mdj900_check.py, sim_dirs.txt and sim_dirs_rev.txt): the same checks, the same audio
and shots as the host build

### transport.sim_asan
(l.320 until release A63)

test player 4's sims under ASan+UBSan with leak checks (FINDINGS Addendum 75): sim_transport.txt + transport_check.py
(CUE held then PLAY, SLIP from a paused deck, KEYLOCK logged, the jog on a paused deck, the early AUTO LOOPs, KEYLOCK
off while playing: the landing on the frame being heard and the sound going on from it, DECISIONS Q132), the same audio
as the host build, and the BROWSE knob's two sims, the same shots

### transport.sim_slip_asan
(l.321 until release A63)

test player 5's slip changes through the sim under ASan+UBSan with leak checks (FINDINGS Addendum 76 §2, §3;
sim_transport.txt + transport_check.py as the leg above runs them): its four new checks (the fourth since §19: PLAY in
phase with SYNC carrying the slip that PLAY started)

### frames.sim
(l.322 until release A63)

the screen copied to the panel only where it changed (test player C; tests/testdata/sim_frames.txt +
tests/frames_check.py, MDJ_SIM_FPS=25 --unit 0x0d on the stick layout: a frame every 40 ms of the sim's time, drawn by
the player and presented through mdj_fb_flip to a model of fb0, turned 180 degrees as on the MDJ-900): after every flip
the model holds the frame; 25 flips a second; the whole frame at the first flip and every 128th; track A playing 10 s
30-65 % of the rows and 4-35 % of the 16-byte spans written (the first unit's whole copy: every one), paused and the
browser idle almost nothing, the browser turned a row every 100 ms at most 40 % of the rows

### leds.sim
(l.324 until release A63)

the MDJ-900's LEDs from the player's state (test player C; tests/testdata/sim_leds.txt + tests/leds_check.py, --unit
0x0d on the stick layout, the same stick served as the other player's on loopback): USB while USB is the source picked
(with a library or without one since release A63's fix round, DECISIONS Q294: the source buttons' leg below has those),
LINK while LINK is (the sim's LINK and UNLINK the source buttons' since test player 6i); since test player 6i (FINDINGS
Addendum 96 §1) the source of the track loaded blinked, since test player 6k (FINDINGS Addendum 98 §1; DECISIONS Q283)
lit solid (the LEDS line gives the blinking ones apart: none of the source's); with track A CUE/PLAY, VINYL (jog mode),
KEYLOCK (master tempo), REV pressed and pressed again (a switch since test player 4, FINDINGS Addendum 75: held and let
go before), the AUTO LOOP button of the loop it set (SHIFT's 1 beat on AUTO LOOP 16's), LOOP IN/OUT, and in a running
loop the one of the two whose end the jog moves blinking, the other dark (release A65); the hot cues; never bits 1, 3,
14, 15 or 22 up

### frames.asan
(l.325 until release A63)

the screen's copy and the MDJ-900's LEDs under ASan+UBSan with leak checks (test player C: sim_frames.txt +
frames_check.py, sim_leds.txt + leds_check.py): the same checks, the same LEDs

### link.sim
(l.326 until release A63)

LINK session (Addendum 53, tests/testdata/sim_link.txt): the other player's stick served on loopback — its export.pdb
fetched and browsed (the library job on its worker thread), track B streamed from it (a loop, a far seek) — renders
BYTE-IDENTICAL audio to the same session on a local stick (since test player 6i, FINDINGS Addendum 96 §1, without its
LINK and UNLINK events there: LINK picks the other player's source even with no other player heard, where it did nothing
before); LINK again: the unchanged library is not fetched a second time

### link.sim_asan
(l.327 until release A63)

the LINK and BEAT SYNC sessions under ASan+UBSan with leak checks (the player's file server thread, the remote library,
the FILE* cookie, the sync; same audio, same checks)

### prolink.captures
(l.329 until release A63)

the real Pro DJ Link captures (MDJ_REAL/prolink: Deep Symmetry's hardware captures from the dysentery project, EPL-1.0,
laid out by tests/real_dir.py --prolink; Addendum 55): 23948 datagrams of 18 captures, all from CDJ-2000nexus players
(0xd4 and 0x11c statuses), DJM-2000nexus mixers and 5 from a Beat Link virtual CDJ (no NXS2, XDJ, CDJ-3000 or rekordbox:
what we read of those comes from the protocol analysis alone — Addendum 55 review finding 7) — every one of a known kind
decodes; every keep-alive, claim, beat, takeover packet and 0x11c status our encoder rebuilds byte for byte except the
announce structure byte 0x21 and the keep-alive's 0x35, where we send the CDJ-3000-compatible values on purpose, and the
status's browse-context, media-slot and display-settings blocks (listed in prolink_test.c); the A and P2 our status
sends are the hardware's (A 0, P2 fa moving, fe stopped); sync_test replays the Sync-Master capture as player 2: every
request and yield the real CDJ made, and in all 224 of its statuses the same MASTER, Mh, Sync_n and SYNC

### prolink_net.host
(l.332 until release A63)

Pro DJ Link on a real network (Addendum 55, tests/prolink_interop.py): the player's sim with --net in one network
namespace (the claim, kernel receive times, the beat thread, paced to the wall clock), tools/mdj_prolink_peer.py as
player 2 — a CDJ at 128 BPM, MASTER — in another, joined by a veth cable (tests/netns_pair.py): number 1 claimed; SYNC
locks (phase within 0.01 beat) and player 2 times our beat packets within 2.5 ms of its own beats (median, by kernel
receive time); MASTER by request (it yields, names us, drops), our beats stay on its clock at the matched tempo; its
request back yielded and followed again; the beat thread on time; every beat arriving (each beat a gap over 1.5 beats at
player 2 lacks is one the player superseded unsent, by its posting's time inside that gap, or one the thread dropped as
late; a beat counted as superseded that player 2 received fails, and a count without its log line — at most one
superseded, counted, in every mode: second review, Addendum 58 and its review F8, F21 and the check of its fixes); the
statistics line's 'superseded unsent N, held N'. All of it is about time itself, half a minute between two programs: a
busy machine is enough to fail it, and its first line says so. Its two networks have names of the run's own, so that two
runs on one machine do not meet

### prolink_net.waits
(l.334 until release A63)

the beat thread's waits in that session (test player 4, FINDINGS Addendum 75): its last line counts waits ended by a
post and at their time, none early and none failed (the box's kernel aside, a wait that slept as it should)

### prolink_net.tsan
(l.335 until release A63)

the same network session with the ThreadSanitizer build of the player: the beat thread against the main loop, race-free
with NO suppression; the same beat accounting (at most one beat superseded, as natively: Addendum 58 review F8; each
lost beat set against the superseded and dropped ones)

### twoaddr.host
(l.336 until release A63)

Pro DJ Link with more than one address on the player's interface (FINDINGS Addendum 60, tests/prolink_twoaddr.py,
tests/testdata/sim_twoaddr.txt): the sim with --net in a namespace whose eth0 has a DHCP-style address,
tools/mdj_prolink_peer.py listening as player 4 on that subnet; at 6 s zcip's 169.254/16 address (scope link, which the
kernel lists first) and another one; at 9-11 s the player's own keep-alive from that other address, three times: one
claim, at the first address, no number lost, player 4 hears player 1 there throughout, and the three counted as ours
from another of our addresses (the player before the fix announced again on the link-local address, logged its number
gone to another device, took number 2 and fell silent for player 4)

### twoaddr.tsan
(l.337 until release A63)

the same with the ThreadSanitizer build of the player: race-free with NO suppression, the same checks

### autocue.levels
(l.339 until release A63)

AUTO CUE at a dB level: the -36 dB cue is at or after the -78 dB one; auto cue off / rb_settings=0 logs nothing

### usb.sim
(l.340 until release A63)

USB hot-plug sim (Addendum 35): a 5 s pull inside the buffered audio is inaudible (bit-exact across it); a long pull
plays the window out then the deck pauses itself once; the stick back -> the track reopens, PLAY resumes at the same
frame, far jumps and LOADs work

### cuewrite.setting_off
(l.341 until release A63)

cue_write=0 in the stick's MDJ/mdj_settings.txt holds from the first mount (Addendum 58: the flag was set before the
stick's settings were read, so at power-on write-back was on; tests/testdata/sim_cuewrite.txt with --save-cues):
write-back off, no write, PIONEER/ byte-identical — and the edit was made (the track loaded, the dropped edit's toast:
Addendum 58 review findings F7, F16)

### cuewrite.pulled
(l.342 until release A63)

a cue edit pending while the stick is pulled and put back (tests/testdata/sim_cuewrite_usb.txt, Addendum 58): the files
are still the ones the track was loaded from (their fingerprints), so the write lands once: track A's DAT and EXT change
and nothing else, and no temp file is left, beside rekordbox's files or in MDJ/ — where two stale ones, as a cut write
leaves them, are taken over; the write lands after the debounce that follows the re-insert, before the unload, and the
sim says the stick mounted (Addendum 58 review findings F7, F15)

### cuewrite.readonly
(l.343 until release A63)

MDJ_READONLY in the stick root turns cue write-back off (Addendum 58 review G2; BRINGUP §6a step 3a relies on it while
the button map is tested): tests/testdata/sim_cuewrite.txt with --save-cues on a stick with an empty MDJ_READONLY and no
settings file — the track loaded and the edit made (its toast), write-back off, no write, no MDJ folder, PIONEER/
byte-identical

### cuewrite.readonly_forms
(l.344 until release A63)

MDJ_READONLY and cue_write as people write them (Addendum 58 review finding F13): Notepad's 'mdj_readonly.TXT' (any
case, any extension, as MDJ_STOCK*) turns write-back off, and so does an MDJ/mdj_settings.txt holding 'Cue_Write = 0'
after a UTF-8 BOM, with CRLF (tests/testdata/sim_cuewrite.txt, --save-cues): no write either time, PIONEER/
byte-identical

### cuewrite.fails_safe
(l.345 until release A63)

cue_write fails safe (Addendum 58 second review S5): 'cue_write=off' in MDJ/mdj_settings.txt turns write-back off and
says so; a settings file saved as UTF-16 (Notepad's 'Unicode') is named in the log, turns write-back off, and is left
byte for byte as it was though the session changes a setting (tests/testdata/sim_cuewrite.txt, then sim_replace.txt with
its MEM and ZOOM, --save-cues; the third review: the UTF-16 run changed no setting, so no save was tried): no write
either time, PIONEER/ byte-identical

### cuewrite.unreadable
(l.346 until release A63)

a pair file that is there but cannot be read at load means no write-back for the track (Addendum 58 second review S7: it
was taken for absent, and the other file was written alone): track A's DAT a folder at the LOAD
(tests/testdata/sim_cuewrite.txt, --save-cues): named in the log, no write, the EXT byte-identical

### cuewrite.not_ours
(l.347 until release A63)

a pair whose files would not come back byte for byte from the writer is left alone (Addendum 58 second review S6: each
file rewritten with the list as loaded must come back the same; the per-entry counts missed tags the writer always
rebuilds): track A's DAT with the EXT's PCO2 tag appended (tests/anlz_odd.py; tests/testdata/sim_cuewrite.txt,
--save-cues): named in the log, no write, both files byte-identical

### cuewrite.would_grow
(l.348 until release A63)

the S6 check's 'may add' (on>bn) branch is pinned (Addendum 58 review finding stick-4): a pair whose write-back would
GROW the DAT and change its bytes is refused (tests/anlz_odd.py --s6grow drops track A's DAT PCOB(0) and appends a PCO2,
beside an EXT with four extra memory cues, so a write-back rebuilds the DAT's PCOB(0) and drops the PCO2 -- so the
rewrite grows and its bytes change): named in the log, no write, both files byte-identical

### cuewrite.no_folder
(l.350 until release A63)

MDJ/ that cannot be made durable stops the write, cues and settings alike (Addendum 58 sixth review stick-6: app_mdj_dir
ignored its fsync results; a sim-only MDJ_SIM_FSYNC_FAIL hook fails the PIONEER/ fsync): the cue save is a failed try
with nothing staged (PIONEER/ byte-identical, the retry log), the settings stay pending and unwritten, no cue write
lands

### diag.no_folder
(l.351 until release A63)

a diagnostics session whose last new folder, MDJ/diag/0, cannot be made durable writes nothing in it (Addendum 58 sixth
review stick-1; since its seventh review's stick-1 MDJ/ and MDJ/diag/ are made durable first, one level at a time, and
the sim-only MDJ_SIM_FSYNC_FAIL=1 fails the FAT fsync of that last level only, as a pull does; =2 and =3, the levels
above: tests/stickwrite_test.c): the diag stops before the MDJ_DIAG rename and before any file is created in MDJ/diag/0,
the log says so, MDJ_DIAG stays in the stick root, MDJ/diag/0 is empty, PIONEER/ byte-identical

### stickwrite.host
(l.352 until release A63)

the stick write paths as the device drives them (Addendum 58 seventh review stick-2, stick-4, stick-1, its eighth review
stick-1, stick-2, stick-3 and that review's fix-up round, its ninth review's stick-3; tests/stickwrite_test.c: the
player in its sim mode, the export read in place), host, under ASan+UBSan with leak checks and as a 32-bit binary: a
setting changed on a stick where MDJ/ cannot be made durable (the sim-only MDJ_SIM_FSYNC_FAIL), then 120 s of the device
main loop's settings flush on the sim's clock — three tries 10 s apart, each logged, the screen told, then none (the
shutdown's flush included), the settings pending; three more after a pull and re-insert, one that writes the file once
MDJ/ can be made (the sixth round's player retried on every 2 ms pass: about 59,000 tries); MDJ_DIAG on a stick without
PIONEER/, two boots: nothing made, the flag kept, the reason logged and drawn (the sixth round's made an empty
MDJ/diag/N a boot); the diag stopped at the level whose fsync fails (MDJ_SIM_FSYNC_FAIL=3, 2, 1: MDJ/, MDJ/diag/,
MDJ/diag/0), nothing made in it, and two good sessions writing MDJ/diag/0 and 1; and the settings toast USB READ-ONLY:
SETTINGS NOT SAVED on each of its two real arms alone, three tries each, the change left pending and nothing made (the
ninth review's stick-3: a player that kept either half of its condition passed every check before) — a write-protected
stick, whose read-write remount the unit's kernel refuses with EACCES (MDJ_SIM_RWFAIL=13), and an NTFS stick, whose
read-write remount succeeds and leaves it read-only, so the mkdir of MDJ/ fails EROFS (the test answers the player's
mkdir as a read-only mount does; no read-only filesystem is mounted)

### cuewrite.one_toast
(l.353 until release A63)

with write-back off by choice the toast says so once a track load, not at every edit (Addendum 58 second review S27:
BRINGUP's calibration presses pads with MDJ_READONLY on): an empty MDJ_READONLY, two edits 3 s apart
(tests/testdata/sim_cuewrite_twice.txt, --save-cues): both logged, one toast, PIONEER/ byte-identical

### cuewrite.out_long
(l.354 until release A63)

a cue edit pending while the stick stays out past the 1.5 s debounce is written once it is back (Addendum 58 review
finding F16: write-back is off while the stick is out, and the edit was marked saved there and never written;
tests/testdata/sim_cuewrite_out.txt: the pull 0.4 s after the edit, the stick back 2.7 s after it): one write, after the
re-insert and before the unload; track A's DAT and EXT changed and nothing else. An edit the stick never comes back for
(pulled, then the track unloaded) is dropped, and said so in the log and on the screen

### cuewrite.swapped
(l.355 until release A63)

a stick swapped while an edit is pending is not written (Addendum 58 review finding F7, the other-USB guard through the
player; tests/stick_swap.sh feeds the session through a FIFO and changes the stick's files while it is out): the
control, nothing changed, writes track A's DAT and EXT once, after the stick is back and before the unload; with another
track's DAT and EXT at track A's path — another stick — the player says OTHER USB, writes nothing, makes no MDJ folder,
and PIONEER/ stays byte-identical

### cuewrite.absent
(l.356 until release A63)

a stick without the loaded track's files while an edit is pending (Addendum 58 review finding F14: it was made writable
and given an MDJ folder, and the write retried until USB WRITE ERROR): a file the track was loaded from and gone now
means another stick — OTHER USB, no retry, no write, no MDJ folder, PIONEER/ untouched

### cuewrite.appeared
(l.357 until release A63)

files absent when the track loads and there after a pull are not written (Addendum 58 review G3: only a file read at the
load, its fingerprint taken, is ever written back): track A's DAT and EXT appear while the stick is out — no write, the
files untouched, the edit's toast says why

### cuewrite.one_unreadable
(l.358 until release A63)

one of the pair unreadable when the write is due (Addendum 58 review G3: a file that cannot be read means neither is
written): track A's DAT emptied after the load — the write fails and says so, twice (the try and the unload), the EXT is
not written, nothing on the stick changes

### cuewrite.asan
(l.359 until release A63)

the cue write-back under ASan+UBSan with leak checks (Addendum 58 second review T3: no leg ran the player's write-back
code under a sanitizer): a write of track A's cues, a swapped stick, and one file unreadable when the write is due
(tests/stick_swap.sh same, other, unreadable, with the sanitizer build): the plain build's outcomes, no sanitizer report

### cuewrite.full_stick
(l.361 until release A63)

a cue edit on a nearly full stick changes neither file (Addendum 58 review finding F3: the DAT was renamed and the EXT's
temp failed, at each of three tries, and the pair diverged; tests/testdata/sim_cuewrite_full.txt on a copy of the stick
in a tmpfs with 64 KiB free, room for the DAT's temp file and none for the EXT's): all three tries fail with ENOSPC and
say neither file was written, write-back turns off, track A's DAT and EXT stay rekordbox's, no temp file is left

### cuewrite.size_limit
(l.363 until release A63)

a cue edit whose EXT temp file cannot be written changes neither file (Addendum 58 review finding F3; not root, so no
tmpfs stick: a 64 KiB file size limit instead, room for the DAT's temp file and none for the EXT's, SIGXFSZ ignored;
tests/testdata/sim_cuewrite_full.txt): all three tries fail with EFBIG and say neither file was written, write-back
turns off, track A's DAT and EXT stay rekordbox's, no temp file is left

### cuewrite.remount_fails
(l.365 until release A63)

a write whose read-only remount fails is written again, and the retry takes the file the stick kept (Addendum 58 review
finding F15, as its check found it: the failed remount's branch, which keeps the file before the write for the next one,
ran in no test; MDJ_SIM_ROFAIL=1 fails the sim's first read-only remount, and tests/stick_swap.sh revert puts track A's
DAT and EXT back as they were at the load while the stick is out — a stick that did not keep the write): the first write
says it is not known to be on the stick and is retried, the retry after the stick is back writes both files once, no
OTHER USB

### cuewrite.holds_old
(l.366 until release A63)

a replace the stick did not confirm keeps the old file open until the stick is synced (the check of Addendum 58 review
finding F2: after a failed folder fsync the old file was let go at once, and the next fsync — the EXT's — wrote the FAT
with the DAT's old clusters free under the DAT's entry; tests/testdata/sim_replace.txt on a stick copy whose MDJ/ cannot
be read, the player root without CAP_DAC_OVERRIDE, or not root, so each folder fsync there fails): both files are still
replaced, the old ones held open across the read-only remount — busy, as the unit's kernel answers while a replaced file
is open, after its sync — then let go and the stick remounted; the write is retried, its loss at the unload said; the
settings file the same; nothing left in MDJ/

### cuewrite.lost_said
(l.367 until release A63)

an edit whose write fails when the track is unloaded is said lost (Addendum 58 review finding F16, as its check found
it: app_unload said so only with the stick out, and the log promised a retry; tests/testdata/sim_cuewrite_unload.txt
under a 64 KiB file size limit, SIGXFSZ ignored: the write fails, and the LOAD of another track unloads track A with the
edit pending): its write there fails too and says it is not tried again, the log says the edit is not written, the toast
says USB WRITE ERROR, the next track loads, PIONEER/ byte-identical

### lossless.copies
(l.369 until release A63)

lossless copies of the real track (ffmpeg from the reference decode): FLAC, WAV, AIFF and a 48 kHz FLAC

### usb.sim_$L
(l.371 until release A63)

the hot-plug session on the $L copy: bit-exact against the reference across the pulls, the track reopens twice (Addendum
36)

### lossless.rate
(l.373 until release A63)

a 48 kHz FLAC plays at the right speed through the clock's base ratio: 100 s of output consume 4.80 M source frames (+-1
%)

### diag.sim
(l.375 until release A63)

diagnostics dump (Addendum 35): MDJ_DIAG on the stick -> MDJ/diag/0/ with report, dmesg, cpuinfo, meminfo, devices, /dev
listing, sysfs attributes; the flag is renamed into the folder (one-shot); the capture prompt renders

### cdj.sim
(l.376 until release A63)

CDJ behaviours sim (Addendum 35): EJECT/LOAD LOCK refuses a load while playing; play mode CONTINUE loads the next track,
SINGLE stops; the end-of-track alert renders; a 500 ms vinyl brake decelerates, then pauses

### soak.real
(l.377 until release A63)

soak (tests/soak_run.py, 5-minute sessions: random DJ traffic on the real track and the library; self-check, underruns
<= far jumps, determinism, ASan+LSan, ARM under qemu, no RSS growth)

### ui.own_artwork
(l.378 until release A63)

ui_test resolves each track's own artwork through the library (track B -> a179, track A -> a46, track C -> none)

### art.real
(l.380 until release A63)

real rekordbox artwork (a46, a179, 80x80 + 240x240) decodes at >= 45 dB vs Pillow

## 7. player: 32-bit (ILP32, like the ARM target)

### deck.x32
(l.394 until release A63)

deck_test as 32-bit binary passes

### rq_table.x32
(l.395 until release A63)

rq_table_test as 32-bit binaries (Addendum 55): the same table with SSE doubles and with the x87's extended precision
(-mcpu=i686)

### sinc_table.x32
(l.396 until release A63)

sinc_table_test as 32-bit binaries (SSE and -mcpu=i686)

### sync_link.x32
(l.397 until release A63)

sync_test, link_test, prolink_test, lib_test and outclock_test as 32-bit binaries pass (Addenda 53, 55)

### plnet.x32
(l.398 until release A63)

plnet_test as 32-bit musl binaries on this kernel (Addendum 55): with the time64 receive-time option musl asks for
first, and with the OLD option as musl asks after the box's 2.6.31 refuses the time64 one (MDJ_PLNET_TEST_OLD_TS):
musl's recvmsg converts the old stamp and the kernel's receive time comes through

### beatclaim.x32
(l.399 until release A63)

beatclaim_test as a 32-bit musl binary (Addendum 58 review F17): the claim word, the race and the post again, as on host

### transport.x32
(l.400 until release A63)

beatwait_test, decprio_test, rotary_test and transport_test as 32-bit musl binaries (test player 4, FINDINGS Addendum
75): the same checks (decprio_test's 29 pinned)

### scratch.x32
(l.401 until release A63)

scratch_test as 32-bit binary passes (the controller's 64-bit tick arithmetic on ILP32)

### thread_stack.x32

The same with musl, whose default comes from the size that zig writes into the program (mdj_thread.h).

### mad_layers.x32

The same eight checks as a 32-bit binary.

### src.x32
(l.402 until release A63)

src_test as 32-bit binary passes (matrix + FLAC/AIFF pairs)

### keylock.x32_splice
(l.403 until release A63)

keylock_test as a 32-bit binary: the two-tone splice test pinned to SoundTouch as on the host (DECISIONS Q131, FINDINGS
Addendum 76 §9): at 0.94, 0.98, 1.0, 1.02, 1.06, 1.08, 1.10 and 1.16 the same lengths and hashes, SoundTouch 2.4.1's
own, from the 32-bit build's arithmetic, and each ratio's measured level, the duration and the pitch, the identity at
1.0; and the runs at 1.08 and 1.0 pass

### keylock.x32
(l.404 until release A63)

keylock_test as a 32-bit musl binary (test player 5, FINDINGS Addendum 76 §1): at 1.08 the duration and the pitch and
the two-tone pins of Sander's decision of 2026-11-21, DECISIONS Q131, at 1.08 (the whole output on the two tones
SoundTouch 2.4.1's own, bit for bit, and the splice measure at its measured level; since Build C, FINDINGS Addendum 76
§19: the run printed them, the leg read only the duration and the pitch), the four checks of the tempo, none failing
(leg 378 runs all eight ratios), its [1] to [6] (19 checks: candidate B's hashes, the spread the same as the library's
order, a period's share, the read positions, the KEY SHIFT's extremes and tempo moves, the square root) and the identity
at 1.0, as on the host

### cues.x32
(l.405 until release A63)

cues_test as 32-bit binary passes

### jog.x32
(l.406 until release A63)

jog_test + resample_test as 32-bit binaries

### ledproto.x32
(l.407 until release A63)

ledproto_test as 32-bit binary passes

### audio_safety.x32
(l.408 until release A63)

audio_safety_test as 32-bit binary passes

### display_safety.x32
(l.409 until release A63)

display_safety_test as 32-bit binary passes (since test player 5 the refresh's measurement and the main loop's frames
against the model too; since test player 5.1 judged by Sander's rule, DECISIONS Q136)

### ladder.x32
(l.410 until release A63)

ladder_test as 32-bit binary passes

### input_tool.x32
(l.411 until release A63)

mdj_input_test as 32-bit binary, fed the same records (Addendum 58 review F23)

### art.x32
(l.412 until release A63)

JPEG decode as 32-bit binary == 64-bit decode (bit-exact)

### parser.fuzz_x32
(l.413 until release A63)

parser fuzz as 32-bit binary (3x300)

### ui.x32
(l.414 until release A63)

ui_test 32-bit render == 64-bit render

### player.x32
(l.415 until release A63)

stream_test + mdj_player sim as 32-bit binaries; sim audio == 64-bit sim audio

### transport.sim_x32
(l.416 until release A63)

test player 4's deck fixes through the sim as 32-bit binaries (FINDINGS Addendum 75; sim_transport.txt +
transport_check.py as in section 5): the same checks, KEYLOCK off's landing and sound against the track's decode
included (DECISIONS Q132), the same audio as the 64-bit sim

### transport.sim_slip_x32
(l.417 until release A63)

test player 5's slip changes through the sim as 32-bit binaries (FINDINGS Addendum 76 §2, §3; sim_transport.txt +
transport_check.py as in section 5): its four new checks (the fourth since §19: PLAY in phase with SYNC carrying the
slip that PLAY started)

### ram.long_mp3
(l.419 until release A63)

RAM with every page locked as on the box (Addendum 54; the 32-bit build with --mlock): a 40-minute MP3 (200 copies of
synth_caseA, 59 MB) costs within 1 MB of the 12-second one — the frame index is sized to the frames (A53 sized it for
the worst case, file/6: +9.8 MB pinned)

### ram.sessions
(l.423 until release A63)

RAM budget with every page locked (Addenda 54, 55; the 32-bit build, --mlock): the BEAT SYNC session on the stick layout
peaks at <= 15 MB (A54: 15.7 MB; the library's arrays sized to the export since Addendum 55) and the LINK session — our
own stick in, the other's served on loopback, its library browsed, track B streamed — at <= 16 MB (A54: 18.6 MB; A53:
35.2 MB with two 8 MiB thread stacks). That session had a loop as well, which takes no memory; since release A65 a
loop moves the CUE point, so the loop is left out here, and ram.cue_point has it

### ram.cue_point

ram.cue_point: the LINK session of ram.sessions with a loop, which takes the CUE point along (release A65, Addendum 107
§3d). Until then no session had a CUE point further in than its track's first beat. The loop comes 4.4 s into the track,
so the point has its whole 4 s kept before it: 705,600 B at 44.1 kHz, or 689 kB (SAFETY D4). The session peaks at <= 16
MB and those 689 kB; and at its end it holds at least 600 kB more than the one without a loop, so the 4 s are in there

### twoaddr.x32
(l.429 until release A63)

the 32-bit player with more than one address on its interface (FINDINGS Addendum 60; tests/prolink_twoaddr.py as in
section 6: the interface's addresses through the kernel's 32-bit SIOCGIFCONF, as on the unit)

### mdj900.x32
(l.433 until release A63)

the MDJ-900's buttons and BROWSE_DIR=/JOG_DIR= as 32-bit binaries (test player part B: tests/testdata/sim_900.txt +
tests/mdj900_check.py, sim_dirs.txt and sim_dirs_rev.txt, as in section 6): the same checks, the same audio and shots as
the 64-bit build

### frames.x32
(l.434 until release A63)

the screen's copy and the MDJ-900's LEDs as 32-bit binaries (test player C: sim_frames.txt + frames_check.py,
sim_leds.txt + leds_check.py, as in section 6): the same checks, the same LEDs as the 64-bit build

### rotary.sim_x32
(l.435 until release A63)

the BROWSE knob's false counts as 32-bit binaries (test player 4, FINDINGS Addendum 75; sim_rotary.txt and
sim_rotary_clean.txt as in section 6): the same shots as there

## 8. ARMv5 binaries under qemu-arm

### jog.arm
(l.447 until release A63)

ARMv5 jog_test, resample_test pass; JPEG decode bit-exact vs host

### probe.arm
(l.448 until release A63)

ARMv5 mdj_probe (the one in the image) runs with 0 failures: the player's startup syscalls work under this kernel (the
box's is older; WARN allowed for SCHED_FIFO)

### probe.arm_one_cpu
(l.449 until release A63)

ARMv5 mdj_probe (the one in the image) on ONE CPU under qemu-arm (tests/probe_tick_test.py --arm): each check prints OK
once (sched_fifo OK or WARN; on ARM a WARN on any kernel: below), 'done: 0 fail', no watchdog, and its ring_barrier line
gives the ring's time ('in N ms', N at least 250 ms, half the 500 rounds' naps of 1 ms: elapsed time, not CPU time, and
at most the run's own time); sent SIGALRM 0.25 s after its nanosleep line (the ring's 500 rounds take at least 0.5 s;
1.5 s in, the ring is over), its own handler prints the watchdog's line naming ring_barrier and 1 to 499 of 500 rounds
done, then '== mdj_probe done: watchdog ==', and it exits 0 (qemu-user's sched_yield is the host's: the unit's is
modelled on the host build only, in section 5); run once more under a seccomp filter on qemu that refuses each writable
MAP_FIXED mmap of 2 MiB or more (how qemu maps a guest's anonymous memory into the 4 GiB it reserves for the guest,
which no ulimit can bound; -s 1M), its malloc_2mb line FAILs, 'malloc(2097152) failed', every other check is as in the
clean run, 'done: 1 fail', exit 0: the allocation is real in the build that ships, whose 12 MB line before it said OK
there without allocating (Addendum 44 §1); and once more with qemu's log of the blocks it runs in the kernel's helper
page and its -strace, in one log, where with qemu's default CPU (the TLS register present) musl's own code never goes:
the probe links src/atomics_mt.c (Sander's decision, 2026-11-13) and its ring's handoff is the player's own acquire
loads and release stores (Sander's decision at the ninth review's triage, 2026-11-13), so two threads call the kernel's
compare-and-swap helper (0xffff0fc0) at least 500 times each, once a round (each release store, atomics_mt.c's exchange,
loops on it; an acquire load calls it only when the word reads 0), the barrier helper (0xffff0fa0) never runs, as the
player calls none, and it ends 'done: 0 fail'; and the first helper-page call after its last writable mmap2 of 2 MiB or
more (malloc_2mb's) is the compare-and-swap, zig's allocator; the probe as found then, its ring's handoff
__sync_synchronize, called the barrier helper 2000 times and the compare-and-swap once; linked with atomics.c a probe
calls neither; and twice more with a seccomp filter on qemu that answers each sched_setscheduler without running it, as
a kernel that grants SCHED_FIFO prio 50 and as one that refuses it, privilege or not here (Sander's decision,
2026-11-13: the sched_fifo line says what the probe knows, where it put its failed readback on qemu; zig's C library,
musl, makes sched_getscheduler a stub that fails without a syscall, so the ARM probe cannot read the policy back and its
line WARNs on any kernel, the unit's too): granted, under qemu's -strace (to a log, -D), its one sched_fifo line is
'WARN kernel accepted SCHED_FIFO prio 50; policy can't be read back (sched_getscheduler=-1: a stub in the C library)',
the log has the request (policy 1, SCHED_FIFO) answered 0 and no sched_getscheduler call, and it ends 'done: 0 fail, 1
warn', exit 0; refused (EPERM), its one sched_fifo line is 'WARN denied (errno 1): the audio thread would run
SCHED_OTHER — xruns possible under load', and it ends 'done: 0 fail, 1 warn', exit 0

### probe.arm926
(l.450 until release A63)

ARMv5 mdj_probe (the one in the image) as an ARM926 under qemu-arm (QEMU_CPU=arm926: Sander's decision, 2026-11-13;
tests/probe_tick_test.py --arm926), on ONE CPU: the unit's CPU, which has no TLS register, so musl takes the path it
takes on the unit, the thread pointer through the kernel's helper page (0xffff0fe0) and its compare-and-swap and barrier
from the page too, where with qemu's default CPU (every other ARM leg) it uses the TLS register and ARMv7's own
instructions: each check prints OK once (sched_fifo OK or WARN), 'done: 0 fail', no watchdog, exit 0; and once more with
qemu's log of the blocks it runs in the helper page, its uname line names an ARMv5 machine and the thread-pointer helper
ran, and two threads call the compare-and-swap helper at least 500 times each, once a round, the ring's release stores,
the player's own (Sander's decision at the ninth review's triage, 2026-11-13; musl's own locks call it too on this CPU,
a few times a thread), the run ending 'done: 0 fail'. Not pinned, as the test's docstring lists word for word: qemu's
ARM926 has VFP and the kernel helper page's version 5, where the unit has no VFP and 2.6.31's page is version 3, so VFP
code or a call of a helper newer than version 3 (cmpxchg64 at 0xffff0f60) passes it; and the probe from before the ninth
review's triage passes its first three checks too (coverage), its fourth, the compare-and-swap count, failing it

### mysetting.arm
(l.451 until release A63)

ARMv5 mysetting_test passes

### hatch.arm
(l.452 until release A63)

ARMv5 hatch_test and stick_test pass (the hand-over gesture, the button polarity and the stick walk, as compiled for the
unit)

### ledproto.arm
(l.453 until release A63)

ARMv5 ledproto_test passes (the records the unit will see, little-endian masks, mux = 1)

### audio_safety.arm
(l.454 until release A63)

ARMv5 audio_safety_test passes (the mirror's PREPARE order and the crash handler as compiled for the unit; the signals
delivered by qemu-user)

### display_safety.arm
(l.455 until release A63)

ARMv5 display_safety_test passes (the pan, the console escapes and the two buffers' sequence as compiled for the unit,
since test player 5 the refresh measured at the start and the main loop's frames, since test player 5.1 judged by
Sander's rule, DECISIONS Q136; a pty under qemu-user)

### ladder.arm
(l.456 until release A63)

ARMv5 ladder_test passes (the ladder decode as compiled for the unit)

### input_tool.arm
(l.457 until release A63)

ARMv5 mdj_input_test, the one in the image, fed the same records under qemu (Addendum 58 review F23: a line a press, the
record when it changes)

### netd.arm
(l.458 until release A63)

ARMv5 mdj_netd (the one in the image) passes netd_test: file service, log stream, beacon, framebuffer SHOT, RESTART
answer as the host build does

### src.arm
(l.459 until release A63)

ARMv5 src_test: WAV/AIFF matrix + FLAC/AIFF pairs bit-exact (dr_flac integer path, big-endian readers)

### sync_link.arm
(l.460 until release A63)

ARMv5 sync_test, link_test, prolink_test, plnet_test, lib_test and outclock_test pass (the sync arithmetic, the LINK and
Pro DJ Link sockets, the beat thread, the library and the output clock as compiled for the unit; plnet_test's times
printed, not checked, under emulation, whose qemu-user has no receive-time option)

### beatclaim.arm
(l.461 until release A63)

ARMv5 beatclaim_test (Addendum 58 review F17): the claim word as compiled for the unit — a compare-and-swap and an
exchange through src/atomics_mt.c's __kuser_cmpxchg helpers

### transport.arm
(l.462 until release A63)

ARMv5 beatwait_test, decprio_test, rotary_test and transport_test as compiled for the unit (test player 4, FINDINGS
Addendum 75): the beat thread's waits (the CPU and the counts checked, the beats' times printed, not checked, under
emulation), the decoder's priority (decprio_test's 29 checks pinned), the knob, the deck

### transport.sim_arm
(l.463 until release A63)

ARMv5 mdj_player (the one in the image): test player 4's deck fixes through the sim under qemu-arm (FINDINGS Addendum
75; sim_transport.txt + transport_check.py as in section 5): the same checks, KEYLOCK off's landing on the frame being
heard and its sound against the track's ARM decode (FPM_ARM: mp3dump built for the unit, as the self-check leg below
decodes it) included (DECISIONS Q132)

### transport.sim_slip_arm
(l.464 until release A63)

ARMv5 mdj_player (the one in the image): test player 5's slip changes through the sim under qemu-arm (FINDINGS Addendum
76 §2, §3; sim_transport.txt + transport_check.py as in section 5): its four new checks (the fourth since §19: PLAY in
phase with SYNC carrying the slip that PLAY started)

### keylock.arm
(l.465 until release A63)

ARMv5 keylock_test as compiled for the unit (test player 5, FINDINGS Addendum 76 §1; tests/keylock_test.armv5 of section
2, under qemu-arm): at 1.08 the duration and the pitch and the two-tone pins of Sander's decision of 2026-11-21,
DECISIONS Q131, at 1.08 (the whole output on the two tones SoundTouch 2.4.1's own, bit for bit, and the splice measure
at its measured level; since Build C, FINDINGS Addendum 76 §19: the run printed them, the leg read only the duration and
the pitch), from the ARM926's own arithmetic, the four checks of the tempo, none failing, its [1] to [6] (19 checks:
candidate B's hashes from the ARM926's own arithmetic, the spread the same as the library's order, a period's share, the
read positions, the KEY SHIFT's extremes and tempo moves, the square root) and the identity at 1.0, as on the host;
since release A59 (FINDINGS Addendum 82 §2: test player 5's Build C check planted a wrong pin at a ratio other than
1.08, and this leg passed it) also the splice test's eight ratios (splice), as the host's and the 32-bit legs run them:
each ratio's length and hash SoundTouch 2.4.1's own and its measured level, the duration, the pitch, the identity at 1.0
(about 55 s under qemu)

### atomics.arm
(l.466 until release A63)

ARMv5 atomics_test (Addendum 55): the player's __sync helpers (src/atomics_mt.c, on the kernel's __kuser_cmpxchg) are
atomic — 4 threads running in parallel under qemu-arm, 200000 rounds each: no increment lost by fetch-and-add or by 1-,
2- or 4-byte compare-and-swap loops (each thread on its own byte or half of a shared word), exchanges conserve their
tokens, a byte spinlock keeps a plain counter exact, acquire/release records never read torn (every read checked, one
made before the writer's first round too: since release A60 the record starts whole, as its seq of 0 says, where it
started all zero and a reader that ran first counted it as torn, a failure by chance under host load: test player 6f2's
last check, its low L4, FINDINGS Addendum 87 §2), malloc/free from every thread keeps every block intact; and from one
thread, 1- and 2-byte values arriving with their register's upper bits set (0xff as 0xffffffff, 0xff + 1 as 0x100,
signed bytes) compare, store and come back right

### rq_table.arm
(l.467 until release A63)

ARMv5 rq_table_test (Addendum 55): the requantization table as the unit computes it (software doubles) == rq_table.dat,
all 8207 entries

### crc_table.arm
(l.468 until release A63)

ARMv5 crc_table_test: the CRC tables as the unit computes them == tests/crc_tables.dat

### sinc_table.arm
(l.469 until release A63)

ARMv5 sinc_table_test: the sinc banks as the unit makes them at start-up == src/dj/mdj_sinc_table.h, all 5200 entries

### bigfont.arm
(l.470 until release A63)

ARMv5 bigfont_test: the trimmed big font as compiled for the unit

### scratch.arm
(l.471 until release A63)

ARMv5 scratch_test passes (the integer scratch controller on the target's arithmetic)

### thread_stack.arm

The same as compiled for the unit, under qemu-arm.

### mad_layers.arm

The same eight checks as compiled for the unit, under qemu-arm.

### deck.arm
(l.472 until release A63)

ARMv5 deck_test, cues_test, stream_test pass

### player.arm
(l.473 until release A63)

ARMv5 mdj_player (the one in the image) sim self-checks against the ARM libmad decode (FPM_ARM differs from x86 by <= 1
LSB), jog frames == host

### stacks.mp3
(l.474 until release A63)

thread stacks (Addendum 54, tests/stack_paint.h): the player as compiled for the unit with every stack painted, under
qemu-arm, the MP3 session — the deepest use stays under half of MDJ_THREAD_STACK (131072 B); the sim's main thread runs
the decoder and the render, so it bounds the decoder and audio threads, and since test player 6k the track's load runs
on its own thread (app_ld_thread), measured on its own line

### stacks.save

thread stacks (FINDINGS Addendum 111): the thread of a save (app_save_job) as compiled for the unit, painted
(tests/stack_paint.h), under qemu-arm while it writes a cue point into a track's two files (tests/savesync_test.c, its part
master): under half of MDJ_THREAD_STACK, and more than 16 KB, so that a save is known to have run on it

### stacks.beat_thread
(l.476 until release A63)

thread stacks (Addendum 55): the Pro DJ Link beat thread as compiled for the unit, painted (tests/stack_paint.h), under
qemu-arm through plnet_test's posts, cancels and burst — under half of MDJ_THREAD_STACK

### player.real_arm
(l.480 until release A63)

ARMv5 player: the real-track session self-checks against the ARM decode; ARM mp3seek_test passes

### mdj900.arm
(l.481 until release A63)

the MDJ-900's buttons and BROWSE_DIR=/JOG_DIR= as compiled for the unit (test player part B: the player of the image
under qemu-arm, tests/testdata/sim_900.txt + tests/mdj900_check.py, sim_dirs.txt and sim_dirs_rev.txt): the same checks;
with BROWSE_DIR=1 and JOG_DIR=-1 (test player C: BROWSE reversed by default on the MDJ-900) the session sounds and looks
as the reversed one without them (the ARM decode's own audio: FPM_ARM differs from x86's)

### rotary.sim_arm
(l.482 until release A63)

the BROWSE knob's false counts as compiled for the unit (test player 4, FINDINGS Addendum 75; the player of the image
under qemu-arm, sim_rotary.txt and sim_rotary_clean.txt as in section 6): the same shots as there

### frames.arm
(l.483 until release A63)

the screen's copy and the MDJ-900's LEDs as compiled for the unit (test player C: the player of the image under
qemu-arm, sim_frames.txt + frames_check.py, sim_leds.txt + leds_check.py): the same checks — after every flip the model
of fb0 holds the frame, the ARM copy's spans and its turn — and the same LEDs

### replace.order
(l.484 until release A63)

the order of each replace on the stick, as compiled for the unit (Addendum 58 review findings F2, F3;
tests/testdata/sim_replace.txt, the ARM player under qemu-arm -strace, tests/replace_order.py): each temp file written
and fsync'd, the old file held open across the rename (its clusters stay allocated), the temp's folder fsync'd, the
renamed file opened and fsync'd (its new entry), the old file closed, its folder fsync'd; the cue pair's two temp files
fsync'd before either is renamed; no sync() — the DAT, the EXT and the settings file

### replace.new_folder
(l.485 until release A63)

the same on a stick without MDJ/ (Addendum 58 second review S1): the cue write makes MDJ/, and before anything is opened
in it PIONEER/ and then the stick root are fsync'd (on 2.6.31 vfat a folder made in the mount keeps its blocks on the
root's buffer list, so an fsync of MDJ/ wrote none of them: a temp's deleted entry stayed in RAM beside the renamed
file's new one, two entries naming one chain); every replace in the right order

### replace.settings
(l.486 until release A63)

the settings save on a stick without MDJ/ (Addendum 58 third review: no leg reached app_settings_flush's own
app_mdj_dir, as the cue write's leg passes --settings outside the stick; tests/testdata/sim_settings_new.txt, a setting
changed and no cue edited, the ARM player under qemu-arm -strace): the save makes MDJ/, and before
MDJ/mdj_settings.txt.tmp is opened PIONEER/ and then the stick root are fsync'd; a first save (no old file to hold: the
open of the settings file fails ENOENT before the rename), its folder and the new file fsync'd in order

### replace.diag_new
(l.487 until release A63)

a first-boot diagnostics session on a stick without MDJ/ makes each new folder durable before anything is made in it
(Addendum 58 sixth and seventh reviews' stick-1, gate-4; tests/testdata/sim_diag.txt, the ARM player under qemu-arm
-strace, tests/replace_order.py --diag): MDJ, MDJ/diag and MDJ/diag/0 one at a time, after each mkdir the stick's own
PIONEER/ (the FAT) and then the folder's parent fsync'd before the next mkdir, the rename or any file in it, and
MDJ/diag/0's new ancestors' parents fsync'd bottom-up to the stick root before its first file (the sixth round made all
three folders first and fsync'd the chain once: MDJ/diag was named on the stick before its own cluster was written,
stick-1)

### replace.diag_folder
(l.488 until release A63)

the same with MDJ/ already on the stick but no MDJ/diag/ (Addendum 58 sixth and seventh reviews' stick-1): MDJ/diag and
MDJ/diag/0 are new, each made durable (the stick's own PIONEER/, then its parent, after its own mkdir) before anything
is made in it

### replace.diag_second
(l.489 until release A63)

the same with a MDJ/diag/0 from an earlier session (Addendum 58 sixth and seventh reviews' stick-1): MDJ/diag/1 is made
durable (the stick's own PIONEER/, then MDJ/diag, after its mkdir) before the rename into it

### stickwrite.arm
(l.490 until release A63)

the stick write paths as compiled for the unit (Addendum 58 seventh review stick-2, stick-4, stick-1, its eighth review
stick-1, stick-2, stick-3 and that review's fix-up round, its ninth review's stick-3; tests/stickwrite_test.c as ARMv5
under qemu-arm): the settings tried three times a mount where MDJ/ cannot be made durable, MDJ_DIAG refused on a stick
without PIONEER/, the diag stopped at each level whose fsync fails and its two good sessions, and the settings toast USB
READ-ONLY on each of its two real arms alone (a write-protected stick, EACCES; an NTFS one, MDJ/'s mkdir EROFS)

### prolink.captures_arm
(l.492 until release A63)

ARMv5 prolink_test and sync_test on the real captures (Addendum 55): every packet decodes and rebuilds as on the host,
the Sync-Master replay the same (its PASSED line and its ok line: a FAIL line carries the same words — review finding 8)

### prolink_net.arm
(l.495 until release A63)

ARMv5 Pro DJ Link on a real network (Addendum 55): the player of the image under qemu-arm -strace in the namespace pair
against the Python CDJ — the claim, SYNC (timed by read time: qemu-user has no receive-time option, so within 0.03
beat), MASTER by request, the handoff back; the same beat accounting (at most one beat superseded: Addendum 58 review
F8; each lost beat set against the superseded and dropped ones); every syscall it made, its beat thread's included, goes
to the audit below

### prolink_net.waits_arm
(l.496 until release A63)

the beat thread's waits in that session, as compiled for the unit (test player 4, FINDINGS Addendum 75): by a post and
at their time, none early, none failed

### twoaddr.arm
(l.499 until release A63)

ARMv5 Pro DJ Link with more than one address on the player's interface (FINDINGS Addendum 60; tests/prolink_twoaddr.py
--arm: the player of the image under qemu-arm, the same checks as section 6's)

### syscall_audit.arm
(l.502 until release A63)

ARMv5 syscall audit (Addenda 41, 49, 53, 55): every syscall the player/probe/netd issue — and the player's LINK session,
link_test, plnet_test, the player's Pro DJ Link session on a network and, since Addendum 58's second review (T1), the
sessions that write the stick (the replace session and the one on a stick without MDJ/, since its fourth review,
boot4-8, the settings save there, and since its seventh, gate-9, the three diagnostics sessions, which also read /proc
and /sys and call klogctl; since test player 6a, FINDINGS Addendum 78 §1, reader_test as compiled for the unit, whose
thread runs the 1 ms reader's own loop, mdj_rd_loop: its reads on a grid of clock_nanosleep, since test player 6b at
both its paces (Addendum 79 §2); and since test player 6b nudge_test as compiled for the unit, whose [5] read the
nudge's level switch file as the main loop did (Addendum 79 §1; the switch gone since test player 6c, Addendum 80 §2, it
reads no file now): the audit
must name all eight, and fails on an --extra trace that is missing, empty or holds no traced call) — exists in
Linux 2.6.31 — less, since test player 4 (FINDINGS Addendum 75), the 30 slots the stock kernel's own sys_call_table
leaves empty, ppoll among them — or is a musl time64 call with a legacy fallback the box has; and no traced call
reboots, loads a module, syncs (sync, syncfs), opens an MTD/UBI/memory device or the kernel's fuse interface, writes
under /proc or /sys, makes an MTD device node or mounts a NAND filesystem (the parser self-tested on planted calls)

### stacks.real
(l.503 until release A63)

thread stacks on the real sessions (Addendum 54), under qemu-arm: LINK (the file server and the library job threads),
BEAT SYNC with the key shift (the stretcher's 32 KB block), and the hot-plug session on the FLAC copy (a dr_flac
re-open) when section 6 made one: every stack under half of MDJ_THREAD_STACK

### cost.no_soft_float

no soft-float helpers in the render/draw/parse paths (the ARM926 has no FPU)

When it fails: soft-float helpers present in the hot headers

## 9. CPU budget on the ARM926: exact instruction counts under qemu-arm (bench/armcount.sh, Addendum 29)

### cost.build
(l.522 until release A63)

cpu_bench builds for ARMv5 with symbols (per-function table)

### cost.periods_build

When it fails: bench/periodmax.c does not build

bench/periodmax.c builds: it splits the emulator's log at each audio period, for the checks of MASTER TEMPO's, the
pause's, the loop dip's and the halving's cost.

### cost.deck_frame

deck screen frame (RGB waveform, 25 fps on the box): $UF ARM instructions (<= 1.0 M; 2.4 M before Addendum 29)

When it fails: deck screen frame costs $UF instructions (> 1.0 M)

When it fails: deck screen frame: armcount gave no count ('$U0', '$U10')

### cost.panel_copy

the deck frame's way to the panel (test player C: mdj_fb_copy, FLIP=1: each frame compared with the one before, the
spans that differ written turned as on the MDJ-900; the first of the ten a whole copy): $PF ARM instructions a frame (<=
0.6 M; the turned whole copy of the first unit's player about 0.32 M, its cost on the unit the memory's)

When it fails: the deck frame's way to the panel costs $PF instructions (> 0.6 M)

When it fails: the deck frame's way to the panel: armcount gave no count ('$P0', '$P10')

### cost.master_tempo

master tempo per second of audio (since test player 5, FINDINGS Addendum 76 §1, SoundTouch's TDStretch, its search
spread over the periods: 46.1 M; the WSOLA's 39 M): $KF instructions (<= 60 M; 146 M before Addendum 29)

When it fails: master tempo costs $KF instructions per second (> 60 M)

When it fails: master tempo: armcount gave no count ('$K0', '$K1')

### cost.master_tempo_192k

master tempo with a 192 kHz source: $KR instructions per second, within 5 % of the 44.1 kHz figure either way — a
bypassed stretcher would cost ~15 M (Addendum 54: the stretcher runs at the output rate; the A53 deck set it up for 192
kHz and spent 261 M)

When it fails: master tempo with a 192 kHz source costs $KR instructions per second (44.1 kHz: $KF)

When it fails: master tempo at 192 kHz: armcount gave no count ('$KR0', '$KR1')

### cost.tempo_periods

the keylock's search spread over the audio periods (test player 5, FINDINGS Addendum 76 §1; cpu_bench keylock_periods, 2
s, bench/periodmax.c): the largest 256-frame period of the keylock at +2, +6 and -6 % takes$KP ARM instructions (<= 1.0
M, the WSOLA's largest, today's peak; 0.26-0.28 M measured); in the library's order, the whole search in one period, $KZ
(> 2 M: the measure sees it)

When it fails: the keylock's largest period: at +2, +6 and -6 %:$KP; in the library's order '$KZ' (wanted 344 periods
each, the largest <= 1.0 M spread, > 2 M in the library's order)

### cost.mp3

MP3 decode (libmad FPM_ARM) per second of audio: $DF instructions (<= 30 M)

When it fails: MP3 decode costs $DF instructions per second (> 30 M)

When it fails: MP3 decode: armcount gave no count ('$D0', '$D2')

### cost.flac

FLAC decode (dr_flac, integer) per second of audio: $FF instructions (<= 15 M; track A: 6.8 M)

When it fails: FLAC decode costs $FF instructions per second (> 15 M)

When it fails: FLAC decode: armcount gave no count ('$F0', '$F2')

### cost.flac_192k

FLAC 24-bit / 192 kHz, level 8 with a -90 dB noise floor (the highest rate the player takes, MDJ_SRC_MAX_RATE) per
second of audio: $HF instructions (<= 60 M; an MP3 is ~20 M — Addendum 54)

When it fails: FLAC 24/192 decode costs $HF instructions per second (> 60 M)

When it fails: FLAC 24/192 decode: armcount gave no count ('$H0', '$H1')

### cost.word_copies
(l.567 until release A63)

the linked memcpy/memset/memmove are the word-wise ones from src/atomics_mt.c (atomics.c's, copied), not compiler_rt's
byte loops

## a key step with MASTER TEMPO on (test player 5, FINDINGS Addendum 76)

### deck.key_step
(l.575 until release A63)

deck_test [22] (test player 5, FINDINGS Addendum 76 §1 and §19; tests/deck_test.c [22], 8 checks, the host's run of leg
129 — the ASan+UBSan, 32-bit and ARMv5 deck_test legs run them too): a key step while the stretcher holds the look-ahead
the clock rendered at the pitch before it, which the deck takes run by run at the pitch each part was rendered at
(mdj_kl_ahead, Build A's runs; until test player 5 all of it at the pitch of the moment, and with SoundTouch's
look-ahead beat 47 of the key-step session went out 4.56 ms late) — with MASTER TEMPO on at 0 %, KEY SHIFT 0 -> +2 -> 0
-> -2 -> 0, each step taken with 3000 frames or more rendered ahead: the heard position (mdj_deck_heard_pos, BEAT SYNC's
and the output clock's) moves on each period by the frames heard at the stretcher's tempo times the pitch they were
rendered at, within 48 frames, over the 40 periods after the step (taken at the new pitch it moved -133 to 685 frames in
a period); and playback leaving the stretcher a period after a key step (keylock off, KEY SHIFT +2 -> +1, then 0; MASTER
TEMPO at +6 %, KEY SHIFT +2 -> 0, then KEYLOCK off) or once the clock rendered at the new pitch, the frames heard still
the old pitch's (two runs ahead; +2 -> 0 and -2 -> +1, KEYLOCK off) goes on from the frame heard next, read back from
the audio, within 2 frames (taken at the new pitch: 41 to 373 frames off)

### beats.key_shift_3000
(l.578 until release A63)

master tempo on and the key shifted every 300 ms (0, +1, -1, +2 ...) at sync_trim_us=3000, at the device's pass rate
(test player 5, FINDINGS Addendum 76 §19: Addendum 58 second review S2's session, tests/testdata/sim_kssteps.txt until
Build A2 gave that name to the scenarios aimed at the S2 and rest-2 rules, DECISIONS Q133 — kept, its events unchanged,
as tests/testdata/sim_ksmton.txt; MDJ_SIM_PERIOD=96, stall_check.py --trim --seams 0): every beat at its trimmed heard
time, none superseded, none lost — each step leaves up to ~95 ms of the stretcher's look-ahead rendered at the pitch
before it, which the deck takes at that pitch (mdj_kl_ahead's runs, Addendum 76 §1); taken at the new pitch, the heard
position jumped by the look-ahead times the step and beat 47 went out 4.56 ms late (the session's purpose before test
player 5 kept, none superseded and every beat on time; its 2 unjudged beats, which the SoundTouch keylock's runs leave
none of, are counted on the aimed scenarios, legs 279 and 280)

### beats.key_shift_20000
(l.579 until release A63)

the same at sync_trim_us=20000, at the device's pass rate and at the gate's (test player 5, FINDINGS Addendum 76 §19;
tests/testdata/sim_ksmton.txt, the runs of Addendum 58 third review rest-2's leg before test player 5): every beat at
its trimmed heard time, none superseded, none lost, in both (without the runs beat 47 went out 4.56 ms late at the
device's 2.2 ms passes; the gate's 11.6 ms passes reach no beat with it)

## the clock's runs, the frame heard (test player 5.1, FINDINGS Addendum 77)

### span.host
(l.586 until release A63)

span_test (test player 5.1, FINDINGS Addendum 77 §10, §11; tests/span_test.c, 20 checks), on the host and under
ASan+UBSan, the same output: the clock's runs — at exactly 1.0 from a whole frame the frames copied as the window holds
them (mdj_pcm_span1), and the 16 taps from a run of the ring looked up once (mdj_pcm_span) — give what test player 5's
per-frame loop (a copy in the test) gives, bit for bit: the audio, the clock (position, playing, ended, the sinc bank)
and what the window was told (want, seek_req, underruns), at the ring's wrap, the window's lower and upper edges, a
cue's pre-roll and where the ring or a pre-roll listed before it takes over, the track's end, fractional positions,
other rates and reverse, both interpolators, blocks of 1 to 4096 frames, flat buffers, 4,500 random renders (each
pre-roll's frames marked, so a frame read from another source shows); and the runs are taken: a 256-frame period at 1.0,
at +6 % and backwards makes one lookup, none a frame (the per-frame loop: 256), and so does KEYLOCK's push of 4,096
frames backwards; where the ring begins anew in that, the 15 frames across it are looked up by themselves (release A65)

### span.x32
(l.587 until release A63)

span_test as a 32-bit binary passes, its output the host's (test player 5.1, FINDINGS Addendum 77 §10, §11)

### span.arm
(l.589 until release A63)

ARMv5 span_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's (test
player 5.1, FINDINGS Addendum 77 §10, §11)

### deck.shown_frame
(l.592 until release A63)

deck_test [23] (test player 5.1, FINDINGS Addendum 77 §9 and §12; tests/deck_test.c [23], 16 checks, the host's run of
leg 129 — the ASan+UBSan, 32-bit and ARMv5 deck_test legs run them too), read back from the audio (a ramp naming its
frames), 256-frame periods: the screen and the jog display at the frame heard (mdj_deck_shown_pos, DECISIONS Q139) —
with MASTER TEMPO at +2 and +6 % it moves on every picture 50 ms apart by the frames rendered x the tempo, within 4
frames, and lies within 10 ms of the frame heard, while the clock (the control) stood still on 15 % of the pictures or
more and ran 50 ms or more ahead; at a hot cue at the cue as it is pressed and a period x the tempo on after the first
period (the clock ~93 ms past it); in a 34 ms loop with more than two laps rendered ahead, in the loop within 10 ms of
the frame heard; with REV going back, within 10 ms; after a pause, on the clock; and the stretcher on a paused deck
(DECISIONS Q140), with MASTER TEMPO and with KEY SHIFT (keylock off): the tail heard, then silence, and over the next
second no sequence made and no candidate searched (it worked on the zeros), PLAY heard from the first frame of the first
period, from the frame it started from (18-78 ms of the stretcher's silence came first); the pause itself the same audio
bit for bit as a twin deck's in SLIP PAUSE, whose stretcher goes on taking zeros (at -8, -6, 0, +6 and +8 %, paused at 8
moments of a sequence each: the stretcher stands only once nothing but silence is left in it); SEARCH held on such a
deck, the scan heard from its first frame; with VINYL SPEED ADJUST's start and a hand on and off its platter, every
frame of every period silent; SLIP PAUSE goes on through the stretcher, its background with it, the shown position on
the stopped clock all the while (the zeros it takes are no track)

### source.shown_frame
(l.593 until release A63)

the screen and the jog display show the frame heard (test player 5.1, FINDINGS Addendum 77 §9, DECISIONS Q139; a check
of the player's source — deck_test [23] runs mdj_deck_shown_pos in the four builds): the deck screen takes its position
from mdj_deck_shown_pos(d) and the jog display from mdj_deck_shown_pos(a->dk.deck), once each, and neither from the
clock any more (mdj_clock_frame, mdj_pos: with the keylock they stood still on a picture in four and ran 15-83 ms ahead
of the sound); nobody but the simulator asks for the loaded deck's mdj_pos. Since release A65 the deck asks for it too,
once each where a jump is timed by what the DJ hears, where a BEAT JUMP goes from at once, and where one that waited does

### cost.tempo_window

the keylock through the decoded window (test player 5.1, FINDINGS Addendum 77 §10-§12; cpu_bench keylock_deck,
bench/periodmax.c, 256-frame periods): MASTER TEMPO at +6 % $K6S and at +2 % $K2S ARM instructions a second (<= 45 M;
test player 5: 56.6 and 55.3 M, the clock's sinc a frame at 1.0), the largest period $k6l and $k2l (<= 0.5 M; 1.45 and
1.42 M, a sequence's input in one period); a hot cue every second inside the window, its largest period $khl, and into a
cue's pre-roll and back every 0.4 s, $kpl (<= 0.5 M; 1.60 M, the stretcher's restart); paused, $KZS a second (<= 1 M and
at most twice the paused deck's without the keylock, $KOS; 30.3 M on the zeros); the control, the clock at 1.0 from a
fraction of a frame (MASTER TEMPO switched on while playing: no copy), $KFS a second and $kfl in its largest period (>=
50 M and >= 1 M: the measure sees the per-frame path)

When it fails: the keylock through the decoded window: MASTER TEMPO at +6 % $K6S and +2 % $K2S a second (<= 45 M),
largest $k6l, $k2l (<= 0.5 M); hot cues $khl, the pre-roll $kpl (<= 0.5 M); paused $KZS a second (<= 1 M, <= 2 x $KOS);
the control $KFS a second (>= 50 M), largest $kfl (>= 1 M)

When it fails: the keylock through the decoded window: cpu_bench keylock_deck gave no count (periods $k6n $k2n $khn $kpn
$kzn $kon $kfn: wanted 172 172 344 344 172 172 172)

## the 1 ms reader, the jog recorder (test player 6a, FINDINGS Addendum 78)

### reader.host
(l.615 until release A63)

reader_test (test player 6a, FINDINGS Addendum 78 §1, §11, §14; since test player 6b, FINDINGS Addendum 79 §1-§2, [5]
the new nudge and [13] the pace; tests/reader_test.c, src/dj/mdj_reader.h, 49 checks since release A59, FINDINGS Addendum
82 §2, §4 and §19: [13] also reads the deadlines the reader asks for; 53 since test player 6g, FINDINGS Addendum 90 §3
and §7: [11] the reader reads first, a check more, and [14] the nudge through a key's wait, three), on the host and
under ASan+UBSan: [1] the mailbox keeps the keys' order: a key read while another waits for the main loop waits behind
it, deck-only or not (10,000 random edges, every action in the order read; a reader acting at once on every deck-only
key puts thousands out of order); [2] no key lost, a full mailbox counting what it could not take; [3] the BROWSE knob's
turns summed while SHIFT is the same, never across a key; [4] every jog count reaches the model, fed every 4 reads of 1
ms and at once at a touch change, never while a key waits, and since test player 6b every read's count and time reaches
the nudge, held while a key waits, none lost (since test player 6g fed read by read at the first open one: DECISIONS
Q199); [5] the nudge (test player 6b, the CDJ's: src/dj/mdj_nudge.h), fed every read: a push at 120, 180 and 270 degrees a
second bends the deck as much fed by the reader as by the main loop's passes (within 3 %) and at every 1 ms read the
same (within 1 %): it does not grow with the calls, as the old one did (the DJ review's PLATTER-9); [6] one read in six
carries a count of the 6 ms sensor, its intervals 6 ms; [7] the touch line through the driver's
keyboard_read_touchwheel: a touch seen three reads late, a one-read glitch a pulse of exactly three reads, which the
reader counts; [8] the BROWSE knob's reversal filter at 1 ms reads; [9] the LED record mdj_out_write's byte for byte,
the stick's mux in each; [10] the thread: every read and LED record on the reader's one thread, the posted state written
once then its change, a refused record tried again after 100 ms, not at every read, stop ends it, a read about every
millisecond; no read and no LED record while it holds the deck lock (its owner tracked: such a loop fails with a
message, never deadlocks the test); [11] the guard (DECISIONS Q157), since test player 6g read first (Q200's fourth
item; FINDINGS Addendum 90 §7): another thread holding the deck lock 60 ms, each hold begun right after a step (test
player 6d, FINDINGS Addendum 81 §6: 6a's holds began anywhere, and one begun between the reader's read and its step
failed the check ~2 % of runs; since 6g's fix round, its independent check's L8, the reader parked in its sleep after
that step until the hold has begun, through the loop's own cns hook, so that a test thread held off the CPU cannot find
a record in hand): in each of five the reader reads the device at its next period, keeps that record whole through the
hold (its periods counted as kept, none skipped) and steps it after with that read's own time, the read in its first
period of the hold by its own clock readings; in every hold its periods counted, going on through the hold, never a
second read; the lock held at random 1-20 ms on a stand-in of the driver (the jog's count added up until a read takes
it, a key's word up for the whole press): every record read stepped once and in order, every jog count, every press seen
down and up; a record read just before another thread took the lock kept whole and stepped in the next free period;
every record, a kept one too, stepped with its own read's time and the time since the record before (release A59,
FINDINGS Addendum 82 §2: the independent check of 6a's follow-up stepped kept records with the period's time, mutation
G8b, and every leg passed); [12] the wait: one reading of the clock a period; clock_nanosleep refused (EINVAL): a
period's relative sleep, never a spin; [13] the pace (DECISIONS Q160): on a stand-in of the driver, a session of idle
stretches, turns, touches and presses: every jog count, every press down and up and every touch change reaches the step
across the changes of pace; idle, a read every 4 ms; a turn or a touch brings the 1 ms reads back at once, counted as
the reader counts its own periods (release A59, FINDINGS Addendum 82 §4; 6b's check timed one gap, the next read within
2.5 ms, and failed when the test's ordinary thread was held off the CPU 4.75 ms beside busy loops): every read stepped
once in a period of its own, the turn's first count shown at the first read after the driver's sample and the touch at
the fourth from the line's change, the period after each 1 ms and the one before slow, then at least 25 reads in the 50
ms after each (the slow pace gives at most 13), and they go on 500 ms after the last count or touch; a run that does not
end in 240 s fails, saying so

### reader.tsan
(l.616 until release A63)

reader_test under ThreadSanitizer (test player 6a, FINDINGS Addendum 78 §1, §11): the reader's thread against the main
side — the mailbox, the LED state and the stop flag under one lock, the LED records written outside it; since the guard
([11]) another thread holding the lock, at random, and taking it between a read and its step — race-free with NO
suppression (run with the address space's randomisation off where the host's kernel needs it for TSan: setarch -R)

### reader.x32
(l.617 until release A63)

reader_test as a 32-bit binary passes, its 55 checks (53 until release A63's first step, FINDINGS Addendum 99: [15], a
browser's key taken out from behind a key that waits for a load; 49 until test player 6g) (test player 6a, FINDINGS
Addendum 78 §1, §11, §14; test player 6b, Addendum 79 §1-§2; test player 6d, Addendum 81 §6; release A59, Addendum 82
§2, §4)

### reader.arm
(l.619 until release A63)

ARMv5 reader_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm (test player 6a, FINDINGS
Addendum 78 §1, §11, §14; test player 6b, Addendum 79 §1-§2; test player 6d, Addendum 81 §6; release A59, Addendum 82
§2, §4, §19; 48 checks (44 until test player 6g: [11]'s read in the hold's first period and [14]'s three): the thread's
cadence, its periods through a hold and [13]'s timing printed, not checked, under emulation; [13]'s pace as the reader
counts it checked)

### jogrec.host
(l.621 until release A63)

jogrec_test (test player 6a, FINDINGS Addendum 78 §2; tests/jogrec_test.c, src/dj/mdj_jogrec.h, 13 checks), on the host and
under ASan+UBSan, the same files: [1] a synthetic session (20,000 reads, the deck's state changing, since test player 6b
the nudge's level with it) round-trips exactly, read back byte by byte from the format, not the writer; [2] a full block
(1,000 records, 1,500 reads) keeps the first 1,000, overwrites none, counts the rest and says it filled; [3] nothing
written while the flag is absent (50 steps of the main loop with reads: no file, no block, nothing recorded), one
recording with the flag, the file written once when it goes and never after; [4] a FIFO (without blocking), a symbolic
link and a folder in the file's place refused, nothing written

### jogrec.x32
(l.622 until release A63)

jogrec_test as a 32-bit binary passes, the same files as the host's (test player 6a, FINDINGS Addendum 78 §2)

### jogrec.arm
(l.624 until release A63)

ARMv5 jogrec_test passes as compiled for the unit, the same files as the host's (test player 6a, FINDINGS Addendum 78
§2)

### jogrec.sim
(l.626 until release A63)

the jog recorder through the player (test player 6a, FINDINGS Addendum 78 §2; tests/testdata/sim_jogrec.txt +
tests/jogrec_check.py, the synthetic track, --unit 0x0d): JOGREC 1, the flag file appearing, starts it; every raw record
the reader reads is recorded — its time, the count as the driver gave it, the touch line, whether a count came, the 2 ms
between — with the deck's state when it changes (playing, VINYL, the tempo PITCH set; since test player 6b the nudge's
level, 1 here, in each); JOGREC 0 writes the file beside the shots: exactly the session's nine reads and three states,
nothing from before or after; tools/mdj_jogrec.py reads it; the same file from the ASan+UBSan and 32-bit builds

### jogrec.sim_arm
(l.628 until release A63)

the jog recorder through the player as compiled for the unit (test player 6a, FINDINGS Addendum 78 §2; the image's
player under qemu-arm): its file passes jogrec_check.py on its own and is the host's

### order.sim
(l.630 until release A63)

the keys' and the jog's order through the 1 ms reader (test player 6a, FINDINGS Addendum 78 §1;
tests/testdata/sim_order.txt, the synthetic track, --unit 0x0d, QUANTIZE off in the settings): with the reader's mailbox
taken once a render block (MDJ_SIM_DRAIN=block: a slow main loop) HOT CUE 1 and AUTO LOOP 4, deck-only, read while
QUANTIZE waits for the main loop, wait behind it (through the main loop), and the platter grabbed while VINYL waits is
fed after it, in VINYL's new mode (CDJ); the audio the same as with the mailbox taken after every record, where both
acted at once, up to 3.9 s: the cue on the grid (the call lands on beat frame 41365), the loop where it was pressed;
after it only the scratch's start moves, a pass later by design; the same under ASan+UBSan, its audio and its own trace

### source.one_reader
(l.631 until release A63)

/dev/keyb has one reader and one writer of its LED records on the unit, the 1 ms reader (test player 6a, FINDINGS
Addendum 78 §1, the DJ review's first risk; a check of the player's source, which only the unit's device path runs:
reader_test [10] runs the reader's loop, and mdj_rd_led_flush's record is mdj_out_write's): the device is read in two
other places only, by the main loop where the reader could not start (`pass.$k` has that it does so only then) and in
MDJ_DIAG's 40 s input capture, which with its LED walk runs before the reader starts; app_leds writes a record only
then, what writes one past the reader, mdj_out_write, is the diagnostics' alone, the reader is started once, after
app_diag, and stopped first thing at the one exit path. Each use of the device's file (kfd) is counted, so a read that is written in another way is seen
too

### source.deck_writes_locked
(l.632 until release A63)

the main loop writes the deck under its lock (test player 6a, FINDINGS Addendum 78 §1; a check of the player's source:
the 1 ms reader acts on the deck at any time, under the lock): app_push_settings, which wrote the deck's settings
(QUANTIZE, VINYL, MASTER TEMPO, the brake, the fader through act_pitch) without it, every caller holding none, now takes
the lock around them. The name that it gives the deck ends in front of the unlock, which stands once, at its end

### source.deck_past_lock

A name that the deck was given to is not used once the deck's lock was let go, not even with the lock taken again: by
then the deck may be another track's, or none, and its memory given back. The 1 ms reader and the audio thread hold the
lock for their own work meanwhile. Whoever needs the deck behind an unlock takes it anew (d=a->dk.deck).

clang.deck_lock follows the pointer itself on every path, not a name that was given it, and no test of ours meets such a
use unless a thread comes between at that moment. This one goes along the ways through each function that has the deck:
an if and its else, each case of a switch, a loop twice, up to where the name ends or is given the deck anew. A name is
also one for a place in the deck (&d->clk) or for another name, the parameter of a function that is given the deck, and
the name that the deck was put there from. A call of a function that lets the lock go for its caller counts as an unlock
(app_track_search is one, found by its first word to the lock). The deck itself returned or put into a field is told.

Three functions may, each in so many statements and for the reason beside its name in the list: app_unload, which took
the deck out under that lock and frees it; app_ld_finish, which asks first, with the lock taken again, whether its deck
is still the one; the simulator's app_sim_push, which has one thread.

It reads words, and C can be written in more ways than it knows. The reviewer of release A65's first step moved each
unlock of the player up, in front of each statement of its stretch: all 78 late uses were told. Of his own 85 odd ways
to write a late use it tells 47. None of the other 38 stands in the source; these are the likelier ones: a name for a
table in the deck (h=a->dk.deck->hot); two names in one declaration; the deck in an initialiser ({.d=a->dk.deck}); a
part of the deck returned or put into a field; an unlock behind a macro; a use in the same statement as the call that
lets the lock go; a goto back; a case that falls through to the next. Nor does it see a function that keeps the deck it
was handed (none of the player's does), and every other word of the player's state that the lock guards.

And it may tell what is right: a use behind a branch that lets the lock go and leaves by break, continue, goto or exit.
Take the deck anew there. FINDINGS Addendum 108 §3.

### source.reader_rules
(l.633 until release A63)

what reach.threads cannot see of the 1 ms reader (test player 6a, FINDINGS Addendum 78 §1, §11, §12; SAFETY D5). That
follows each call of the reader's, through every key and every function: no allocator, no wait for the deck lock, no
message on the screen, and no line said but in app_rd_step. Two things stand here. When that line is said: its four
prints stand behind the simulator's question. And a branch that is built for the unit's processor alone, as it reads what
gcc makes of the source on this computer: only atomics.c and atomics_mt.c have one, and the borrowed code (__arm__,
counted).

### order.sim_x32
(l.634 until release A63)

the keys' and the jog's order through the 1 ms reader as a 32-bit binary (test player 6a, FINDINGS Addendum 78 §1;
sim_order.txt as above, MDJ_SIM_DRAIN=block): HOT CUE 1 and AUTO LOOP 4 wait behind QUANTIZE, the grab is fed in VINYL's
new mode, the call lands on beat frame 41365; its audio the host's with the mailbox taken after every record up to 3.9
s, and the host's with it taken once a block in full

### order.sim_arm
(l.636 until release A63)

the keys' and the jog's order through the 1 ms reader as compiled for the unit (test player 6a, FINDINGS Addendum 78 §1;
the image's player under qemu-arm, sim_order.txt as above): the same checks within its own build, its libmad being
FPM_ARM's — with the mailbox taken after every record HOT CUE 1 and AUTO LOOP 4 act at once, with it taken once a render
block they wait behind QUANTIZE and the grab is fed in VINYL's new mode; the audio the same up to 3.9 s, the call on
beat frame 41365 in both

## the far jump (test player 6a, FINDINGS Addendum 78)

### farjump.host
(l.644 until release A63)

farjump_test (test player 6a, Build B; FINDINGS Addendum 78 §6, §7; DECISIONS Q144, the far-jump study's two safe parts;
tests/farjump_test.c, src/dj/mdj_pcm.h, 44 checks since test player 6f2, 47 since its check's fixes, 64 since release A65,
whose part [7] is a jump that waits for its beat, far outside the window or just below it: RELOOP, BEAT JUMP, SLIP's way
back), on the host and under ASan+UBSan with leak checks, the same output, on WAV sources it writes: [1] a cue's
pre-roll is 0.544 s of the source and never fewer frames than before (24,000 at 44.1 kHz and below, 26,122 at 48, 52,244
at 96, 104,489 at 192 kHz), and the pre-rolls the decoder builds at a cue point and at the slip shadow are that long and
the source's; [2] one decoder step from windows laid out by hand, against test player 5.1's step (a copy in the test;
its fill order since test player 6d the window's, Addendum 81 §1, so that [2]-[4] compare 6a's guard and pre-rolls
alone): a playhead at the window's top (its taps reaching above it) or above it, up to a pre-roll above, that a valid
pre-roll holds with 1152 frames after it, fills on from the top — the window kept, no seek, the new frames the source's
— where today's step re-centres; every other case exactly today's step (more than a pre-roll above, the pre-roll
invalid, 1151 frames after the playhead, no pre-roll, an empty window, the track's end, under the window, inside it);
[3] ten far hot cue jumps 1.5 s apart at +6 %, MASTER TEMPO on and off, on a model of the unit's one CPU (the far-jump
re-check's, in integers: the study's instruction counts for MP3 44.1 and 48 kHz and FLAC 24/96 and 24/192, nominal and
the slow corner; the decoder's priority as mdj_decprio_update gives it; a step seen only once its CPU is paid): one
re-centre a jump and no silence, where today's step restarts behind the pre-roll (FLAC 24/96, both corners; 24/192
nominal) and goes silent (but for 24/96 nominal with MASTER TEMPO on: today's smallest margin 32 ms), the MP3s' smallest
margin after a jump no smaller than today's, FLAC 24/192 at the slow corner with less silence than today's (with MASTER
TEMPO on, not none); [4] test player 4's case: 25 s of steady play over pre-rolled cue points beside 1, 3 and 5 busy
threads (FLAC 24/96, both corners): no silence, what the decoder keeps ahead and its urgent stretches exactly today's;
[5] (test player 6f's check, M1, FINDINGS Addendum 85 §11) ten far hot cue jumps 4 s apart (MP3 44.1 kHz, MASTER TEMPO
off) and 3 s apart (MP3 48 kHz, MASTER TEMPO on) beside a busy nice-0 thread at the slow corner, rules A and B, without
and with the 4 s before the hot cues (and 6f's 0.544 s from them): without the main loop's kick all eight runs go
silent, with it (mdj_decprio_kick at each of its passes, 2 ms apart while not drawing and right after each flip) none;
since test player 6f2 (FINDINGS Addendum 86; DECISIONS Q217; 44 checks; [3]-[5] under rule A, 6f's default, as written)
the same jumps with the store from the hot cues (1 s since DECISIONS Q218; 2 s as 6f2 was first built): under A, B and U
no silent period without the kick or with it, and U without a store none with the kick; since test player 6f2's check
(its M1, FINDINGS Addendum 86 §14; DECISIONS Q221; 47 checks) [6] the deck's transport playing backwards (mdj_deck_back)
in 16 states laid out by hand (REV playing, SEARCH back scanning playing or paused, SEARCH forward with REV: yes; paused
REV, SEARCH back with REV, the platter under a hand or coasting, SLIP PAUSE: no; CDJ mode's touched jog with REV: yes),
and reverse play on the model: two seconds from A, a far hot cue jump to B, REV at 1x for 8 s or SEARCH back at 4x for 3
s from 1 and 3 s after it, with and without the 4 s kept before B, beside 1-3 busy threads (MP3 44.1 kHz, the slow
corner): U as checked, the main loop never setting back, silent in 10 of the 12 REV runs and all 12 SEARCH back runs;
with the fix (the main loop's pass setting back from the deck, as app_input_drain does) REV silent in none, as B and A,
SEARCH back silent only where B is too, and fewer silent periods than as checked in every run where it had any

### farjump.x32
(l.645 until release A63)

farjump_test as a 32-bit binary passes, its output the host's (test player 6a, Build B; FINDINGS Addendum 78 §6, §7)

### farjump.arm
(l.647 until release A63)

ARMv5 farjump_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's
(test player 6a, Build B; FINDINGS Addendum 78 §6, §7)

## the reader beside the main loop (test player 6a, FINDINGS Addendum 78)

### rdmain.host
(l.655 until release A63)

rdmain_test (test player 6a's follow-up, FINDINGS Addendum 78 §11-§14; DECISIONS Q147, Q157; tests/rdmain_test.c: the
player's own input path, src/mdj_player.c included whole with its main renamed, a socketpair for /dev/keyb, the deck
loaded without its decoder thread, no audio thread; 17 checks since release A59, 18 since test player 6f2 (FINDINGS
Addendum 86: [3] with a per-frame record running, the reader's own counts read in its loop's tick after the deck lock is
let go, and stored), 21 since test player 6g's fix round (FINDINGS Addendum 90 §11: [7]), 28 since release A65 ([8] came, and [1], the
switch that kept the reader off, went: DECISIONS Q308)), on the host and under ASan+UBSan with leak checks: [2] the main
loop with the reader off, against test player 5.1: every key edge acted on in the pass that read it, in 5.1's order (a deck-only key and a
main-loop one in either order, SHIFT's, PLAY), nothing left waiting after a pass; the jog model fed once a pass with
that read's own count, time and touch, mdj_jog's arguments exactly as 5.1's main loop gave them; the fader in its pass;
the hatch's two prompts and its hand-over in the passes 5.1's handler gives; the LED records app_leds writes those of
5.1's writer byte for byte, a refused one tried again with the next state; [3] the real reader thread beside the
device main loop's functions: TEMPO RANGE acted on by the main loop, not the reader; every edge a feeder makes (every
key the MDJ-900 has but the browser's and the loads') acted on once, in the order made; on the reader's thread only the
deck-only keys, by the test's own copy of the list; nothing lost; the LED records 14 bytes with the stick's mux (16,
wrongly, before release A59: FINDINGS Addendum 82 §2); the hatch's hand-over; the main loop holding the deck lock 30 ms:
the reader skips those periods, the player's count, and reads on; [4] a HOT CUE read while BROWSE's push loads a track
(the deck lock released, the load blocked on a FIFO) is not acted on until that key is done (the check's X6); [5] one
read during CONTINUE's load is not acted on during it, but after it (the check's finding 3); [6] (release A59, FINDINGS
Addendum 82 §2: the independent check of 6a's follow-up found the reader's no-allocation rule pinned only by reading the
source) over [3]-[5] no allocator call on the reader's thread once its function runs, counted by thread: its step, the
deck-only keys it acts on and their callees (a HOT CUE registering its pre-roll at once, the check's X1, fails here);
[7] (test player 6g's fix round, its independent check's L6: SAFETY D5's no print with the deck lock held rested for the
reader on the lexical leg above, which reads no callee) over [3]-[5] no stdio call on the reader's thread, with the deck
lock or without it (fprintf, vfprintf, printf, fwrite, fputs, fputc, putc, putchar, puts, perror, fflush, the player's
headers' calls too, hooked before the first of them is included), and nothing said there through the player's fprintf
(its count 0); a line said on the real reader's thread through the player's fprintf (act_key's hook, a deck-only key
acted on in the reader) not printed, no stdio call there, counted, and said once by the main loop's own app_rd_say;
every deck-only key of the test's list acted on as the reader acts on one (act_key under the deck lock, its context set)
on a thread named as the reader, down and up, unshifted and with SHIFT, from four states of the deck: no stdio call
there, nothing said through the player's fprintf, and no allocator call either ([6]'s count); [8] which keys the reader
acts on, asked of the player's own app_key_deck_only for every key there is: test player 6a's list and no other
(FINDINGS Addendum 78 §1, §12: a key added there would act in the reader on state that the main loop reads without the
lock), that is PLAY (not with BEAT SYNC on and not master), CUE, HOT CUE 1-8, LOOP IN, LOOP OUT, RELOOP, /2, X2,
AUTOLOOP, BEAT LOOP, CALL -/+, SLIP, REV, SEARCH -/+, PITCH BEND -/+, BEAT JUMP -/+, MEMORY, DELETE, the eight AUTO LOOP
keys and LOOP ROLL; each AUTO LOOP key has its own length and its own name in the log, which two tables give by the
order of the keys; and each of these keys does something to the deck, which is compared byte for byte before and after
it, playing in a loop, playing on a memory cue and paused.

And of [8] what a key does that nothing else here would miss (FINDINGS Addendum 108 §13): which of them are timed, for
the latency probe and for the other players, who are told of such a press at once; which keys are the browser's and
the two sources', MENU but not SHIFT and MENU; that BEAT JUMP goes as far as the reader's own copy of the setting
says, and with SHIFT four times that; that MEMORY stores the cue point, and with SHIFT deletes the memory cue here;
and that LOOP ROLL, let go when another track has come, leaves that one's loop alone

### rdmain.tsan
(l.656 until release A63)

rdmain_test under ThreadSanitizer (test player 6a's follow-up, FINDINGS Addendum 78 §12, §14; the independent check's
M1): the player's real 1 ms reader thread against the device main loop's own functions and the test's feeder, the
decoder and audio threads left out (the window's lock-free split, reported on its own: Addendum 78 §14), race-free with
NO suppression, all its checks passing (run with the address space's randomisation off where the host's kernel needs it
for TSan: setarch -R); a key the main loop owns acted on in the reader (the check's X2: TEMPO RANGE) is reported here as
well as in [3]

### rdmain.x32
(l.657 until release A63)

rdmain_test as a 32-bit binary passes, all its checks (test player 6a's follow-up, FINDINGS Addendum 78 §11-§14)

### rdmain.arm
(l.659 until release A63)

ARMv5 rdmain_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, all its checks (test player
6a's follow-up, FINDINGS Addendum 78 §11-§14)

### source.reader_start
(l.661 until release A63. Until release A65 there was a switch that kept the reader off, and the check had its name:
DECISIONS Q147, Q308)

the 1 ms reader starts once, after app_diag, and main makes one pass after the other behind the start (FINDINGS Addendum
78 §11; a check of the player's source, whose device path only the unit runs). That a pass reads /dev/keyb itself where
the reader's thread could not start, through the reader's step, is `pass.$k`'s

### source.priorities
(l.663 until release A63)

the 1 ms reader runs below the audio thread (FINDINGS Addendum 78 §12; the independent check's M2): the player's build
asserts that MDJ_RD_PRIO (mdj_reader.h) is above 0 and below MDJ_AUDIO_PRIO, the SCHED_FIFO priority thread_prio_audio
gives the audio thread, so a reader at or above it does not compile, and this check holds the assertion; those were the
player's only two priorities until test player 6l, whose beat thread runs between them (MDJ_BEAT_PRIO, 45, asked for in
src/dj/mdj_plnet.h and asserted beside this one: FINDINGS Addendum 100 §5; plnet.priority has that one); since release
A60's review (its low L2) thread_prio_audio keeps the kernel's answer in g_au_fifo (1 granted, the refusal's error
negated), the device's decoder thread gives its window that word first (dec_thread: w->rt, mdj_pcm.h frees a cue part's
buffer only while it is 1) and the main loop says a refusal once after taking the audio thread's lines (app_au_rt_say);
aulog_test [2] and [5] and preroll_test [13] run them

### source.unlocked_closed
(l.664 until release A63)

source.unlocked_closed: test player 6a's two unlocked accesses closed, and CONTINUE's load holding the reader off
(FINDINGS Addendum 78 §13; the independent check's finding 3; a check of the player's source, rdmain_test [5] running
the hold): load_gen is bumped only under the deck lock (LOOP ROLL reads it in the reader); the deck's count of its cue
changes is read only under it, where the player asks whether one is still to be saved (app_cue_pending) and where it
makes the copy that a save writes (app_cue_copy); the reader is held under the lock (app_ld_await) before CONTINUE's first step and let go after
its load (release A64: app_walk_begin, app_walk_step, TRACK SEARCH's too; FINDINGS Addendum 105 §8g), and that load is
from the loaded track's own library (a->trk.track_remote: FINDINGS Addendum 96 §2)

## the CDJ's nudge (test player 6b, FINDINGS Addendum 79)

### nudge.host
(l.671 until release A63)

nudge_test (test player 6b, FINDINGS Addendum 79 §1, §6; DECISIONS Q154-Q156, Q170: the CDJ-2000NXS2's nudge as its own
firmware does it; since test player 6c, Addendum 80 §2, Q174, level A only, exactly the CDJ; tests/nudge_test.c,
src/dj/mdj_nudge.h, src/dj/mdj_deck.h, 33 checks; the firmware's rule written in the test from the measurement, not from the
header), on the host and under ASan+UBSan: [1] the CDJ's measured points exactly (110 -> 0.60 %, 135 -> 2.04, 180 ->
4.80, 270 -> 10.20, 360 -> 15.60, 540 -> 26.40, 720 -> 37.32; P 545-550 -> 0.12, P 551-556 -> 0; 805 and over -> 42),
the rule (P rounded, pct = (277780 / P + 5) / 10, 0.12 % a percent above 50, at most 42 %) at every eighth of a degree a
second to 1500 both ways; its table, a steady turn at 12 speeds, its count every 6 ms read every 1 ms, six phases: no
bend at any read under the zero, the mean within 0.1 points of the rule at every speed, a turn back as much back, at
most 42 %, every read's bend a whole number of steps, steady within 0.6 points read by read; [2] the first bend exactly
at the first read after the end of the first fixed 60 ms block whose counts came to 50 (the CDJ's 42 of 3240 a turn), at
135-360 degrees a second, six phases each; a push of 7.6 degrees split by a block's end never bending, inside one block
bending at its end; a quick push of less never bending; the bend held while the next count is not yet 8 ms late, then 0
within 28 ms of the last count and exactly 0 after (no tail); the threshold, a block of 50 counts opening the check and
49 not; the blocks running on through a pause in the counts (a second push 65 ms after the first bending at once), not
through reads away for 130 ms; the counter's change taken with its sign (a tremble forward and back in one block opening
nothing); [3] the deck: a push at 270 degrees a second makes the rate 1.102x, back to exactly 1.0 after; under the hand
no nudge in VINYL mode, the same push nudging in CDJ mode; none on a paused deck; after a grab of 0.3 s or 20 ms, let go
at 0.9x (faster than the tempo it coasts since test player 6c), the nudge starting afresh; with no read after the push
the render's own clock ending it within 28 ms and a period; the bend added to the tempo as a share of nominal speed (at
+6 % and -6 % 1.162x and 1.042x, not 1.168 and 1.036); the clamps (1000 degrees a second 1.42x; at +80 % 2.0x; backwards
at -80 % 0); [4] the keylock (Q155): a 1 kHz sine at a 10.2 % nudge comes out at 1 kHz with MASTER TEMPO on while the
frame heard moves 1.102x (at +6 %: 1.162x, still 1 kHz), and at 1.102 kHz without it; [5] one level (Q174): the header's
rule the CDJ's (its zero at 50 %, 0.12 % a percent, the check 42 of 3240 counts, 42 %), no level table, and the bend and
the deck's read taking no level (the level switch's file is gone: its tests with it); [6] SEARCH held takes no nudge:
exactly 4x with MASTER TEMPO and without; [7] a read of 2^30 - 1 counts bends +42 %, backwards -42 % (nothing wraps); a
run that does not end in 120 s fails, saying so

### nudge.x32
(l.672 until release A63)

nudge_test as a 32-bit binary passes, its 33 checks (test player 6b, FINDINGS Addendum 79 §1, §6; level A only since
test player 6c, Addendum 80 §2)

### nudge.arm
(l.674 until release A63)

ARMv5 nudge_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 33 checks (test player
6b, FINDINGS Addendum 79 §1, §6; level A only since test player 6c, Addendum 80 §2)

### nudge.sim
(l.676 until release A63)

the nudge through the player, level A only (test player 6b, FINDINGS Addendum 79 §1, §3, §6; since test player 6c,
Addendum 80 §2, DECISIONS Q174, its one level; tests/testdata/sim_nudge.txt + tests/nudge_check.py, the synthetic track,
--unit 0x0d, MDJ_SIM_PERIOD=256, the device's period): the jog's PUSHes read every 1 ms through the real decode and the
reader's step; the level switch is gone: its sim events NUDGELEVEL and NUDGEGONE are unknown to the player (3 and 1), no
NUDGE toast at all, every push at level A (6b's player switched to B and C at them); for consistency with the C code,
each push's shift (the frame heard against the deck's tempo) within 8 % and 0.4 ms of the checker's model, which is
src/dj/mdj_nudge.h's own algorithm (the 20 ms window, the late rule, the fixed 60 ms blocks from the nudge's clock the
player's line names — each push's the last one's plus its reads — the CDJ's P and percent, the steps, the 42 % clamp)
written again in Python (with keylock within 12 % and 1.5 ms): it shows the player feeds and applies the estimator as
its rule says, not that the rule is the CDJ's, which nudge_test [1] checks against the measured figures; for fidelity,
against the CDJ's own firmware as measured in the emulator (the main tree's FINDINGS Addendum 68): a 1 s push at 180
degrees a second moving the track within 2 ms of the CDJ's 46.2 ms, a push at 90 not moving it (the CDJ's 0.0); the
three pushes at 180 the same; a turn back moving it back as far; the jog recorder's state records carrying the level, A,
in every one; the same file and pushes from the ASan+UBSan and 32-bit builds

### nudge.sim_arm
(l.678 until release A63)

the nudge through the player as compiled for the unit, level A only (test player 6b, FINDINGS Addendum 79 §1, §3; since
test player 6c, Addendum 80 §2; the image's player under qemu-arm): nudge_check.py passes on its log and file on its
own, the recorder's file and the pushes' lines the host's

## the digital output, a platter let go, START and STOP TIME (test player 6c, FINDINGS Addendum 80)

### mirror.host
(l.686 until release A63)

mirror_test (test player 6c, FINDINGS Addendum 80 §1; DECISIONS Q179: the digital output's dropouts, the main tree's
Addendum 71; tests/mirror_test.c, src/common/mdj_audio.h, 19 checks since 6c's follow-up, Addendum 80 §10), on the host and
under ASan+UBSan: the S/PDIF mirror through mdj_mirror_open/_write/_depth/_rewind themselves against a model of the two
cards on one simulated clock as the stock 2.6.31 kernel runs them (the hardware pointer a period at a time, the start
and stop thresholds, non-blocking writes, the 15 ms stop with interrupts off at a mirror xrun): [1] the S/PDIF's clock
+-78 and +-300 ppm and 0 against the DAC card's, 10 minutes at 256 x 4: no mirror xrun, no dropout of the main output,
no write refused (test player 6b's mirror ran dry every ~149 s at +78 ppm), and its start at the main output's depth
plus a period; [3] one 12 ms hold-up of the audio thread, [3b] 15 ms at +-78 ppm: no xrun; [4] the main output stepped
up to 256 x 5 (mdj_mirror_depth): none, and the mirror after each write at least as deep as it; [5] rewind on jumps
(audio_rewind): the mirror given back as much as the DAC, holding at least as much as it after each jump (6b's went down
to the DAC's margin and came back under it), no xrun with a jump every 2 s; [6] a card that refuses 8 periods: the main
output's own geometry, 256 x 4, not the driver's nearest (128 x 4), kept at three periods, its drift corrected; [6b]
(6c's follow-up) a card that refuses 8 but takes 7, 6 or 5 periods: the most it takes, 256 x 7, 6, 5 (6c as built: 256 x
4), its drift corrected (and, info, how 10-15 ms hold-ups fare on each: the 4-period fallback corrects drift, not
hold-ups); [7] no mirror (--pcm2 none): no call at all; [8] (6c's follow-up) a busy device (EBUSY): one open's ~2 s of
retries, not one for each geometry (6c as built: two, ~4 s in the audio thread), a device not there: one open

### mirror.x32
(l.687 until release A63)

mirror_test as a 32-bit binary passes, its 19 checks (test player 6c, FINDINGS Addendum 80 §1, §10)

### mirror.arm
(l.689 until release A63)

ARMv5 mirror_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 19 checks (test player
6c, FINDINGS Addendum 80 §1, §10)

### backspin.host
(l.691 until release A63)

backspin_test (test player 6c, FINDINGS Addendum 80 §4; DECISIONS Q177, Q178: the CDJ-2000NXS2's VINYL rule around the
hand, as the main tree's Addendum 70 measured it on its firmware; tests/backspin_test.c, src/dj/mdj_deck.h, 35 checks since
6c's follow-up, Addendum 80 §10; the platter's counts as the MDJ-900's driver gives them, read every 1 ms through the
reader's own feeds), on the host and under ASan+UBSan: [1] let go turning back at 12 degrees a second a coast, at 10
none (the start from 0.05x); forward at 1.10x a coast, at 0.90x playing on at once; at +6 % 1.07x a coast and 1.05x not;
let go while the platter's meter reads 6 % (a count back every 8 ms) a coast, 5 % (every 9 ms) none; a still platter the
start from 0; [2] a coast follows the platter as under the hand (-2x for 0.6 s takes the track back 1.2 s) until it
turns back slower than 11 degrees a second, then the start forward from about that speed at the start's rate; a forward
spin's ends at the tempo, playing on; a platter stopped dead at -1x: the tempo at once, at +50 % the start from its last
speed as a share of the tempo; a coast whose reads stop ends 120 ms after the last; [3] the ramps straight lines in
speed, the whole swing in the knob's time at 0 % and at +50 %, a part of it that share; [4] a hand resting on a playing
deck brakes it at the brake's rate and the deck stands, on a starting deck from where it got to, let go the start from
where the brake got to; a still hand after a scratch stands the track, no brake; [5] PLAY/PAUSE brake and start at the
knob's rates in VINYL mode; CDJ mode unchanged: at once, a touch does nothing but the nudge, no coast; [6] VINYL SPEED
ADJUST on TOUCH: the let-go at once; on RELEASE: a resting hand stops at once; [7] PAUSE during a coast pauses at once;
since 6c's follow-up (DECISIONS Q178, Q181): [8] VINYL switched off (mdj_vinyl_set, as the VINYL key and a settings push
do it) during a backspin's coast ends it at once and CDJ mode runs no start ramp as the platter slows (keylock off and
on; the independent check's medium), during PLAY's start ramp the tempo at once, during PAUSE's brake paused at once,
during the touch's brake the tempo at once; [9] a hand resting on the platter during PAUSE's brake: the brake goes on
from the ramp's speed (0.75, 0.58, 0.36x 50, 300 and 600 ms after a touch at 0.79x, 1,411 ms), and let go the deck stays
paused (as cdjbackspin.py); held until the brake has run out it stands paused under the hand, a turn is the scratch, the
let-go leaves it paused; PAUSE under a hand resting on a deck that coasted or was scratched before: it stands (6c as
built: 0.7 s back, the scratch's stale state); [10] the CDJ's follow limit, 7.99x: a backspin at 10x under the hand goes
back at 7.99x, the coast after a let-go at 10x at 7.99x too (no jump), 7.5x 1:1, a flick at 10x the platter's turn with
every part over 7.99x at 7.99x (10,555.6 ms within 25), one at 6.75x 1:1

### backspin.x32
(l.692 until release A63)

backspin_test as a 32-bit binary passes, its 35 checks (test player 6c, FINDINGS Addendum 80 §4, §10)

### backspin.arm
(l.694 until release A63)

ARMv5 backspin_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 35 checks (test player
6c, FINDINGS Addendum 80 §4, §10)

### knob.host
(l.696 until release A63)

knob_test (test player 6c, FINDINGS Addendum 80 §5; DECISIONS W46, Q180, and Q181 since its follow-up, Addendum 80 §10:
the START and STOP TIME knobs on the CDJ's scale; tests/knob_test.c, src/dj/mdj_knob.h, 5 checks since release A65,
when the file went that changed the scale, DECISIONS Q308; the CDJ's step table
written in the test), on the host and under ASan+UBSan: [1] T(v) the CDJ's time at each byte of its table within 0.06 ms
(64 -> 60 ms, 128 -> 330, 192 -> 1,411, 255 -> 5,548), linear in between, 0 up to 11, never falling; [2] v = 255 k /
254 rounded and held to 255 (Addendum 81 §5: 0 and 254 are the ends the unit reads); [3] a knob is instant fully left
and 5,548 ms fully right; [4] the knobs on unit types 0x01, 0x05, 0x09, 0x0d only

### knob.x32
(l.697 until release A63)

knob_test as a 32-bit binary passes, its 5 checks (test player 6c, FINDINGS Addendum 80 §5, §10)

### knob.arm
(l.699 until release A63)

ARMv5 knob_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 5 checks (test player 6c,
FINDINGS Addendum 80 §5, §10)

### backspin.sim
(l.701 until release A63)

the CDJ's VINYL rule through the player against the CDJ's model (test player 6c, FINDINGS Addendum 80 §4; DECISIONS
Q177, Q178; tests/backspin_check.py, the model cdjbackspin.py's simulate_cdj copied from the main tree's Addendum 70,
the synthetic track, --unit 0x0d, MDJ_SIM_PERIOD=256): eight synthetic jog traces (a backspin flick, the flick caught, a
scratch let go creeping forward, a forward spin, a hand resting 1 s, a slow turn back, PAUSE and PLAY, and since 6c's
follow-up, Addendum 80 §10, a hand resting on the platter during PAUSE's brake: the brake on from the ramp's speed,
paused after the let-go), each with the START and STOP TIME knobs both at the CDJ's bytes 0, 128 and 192 (its 0, 330 and
1,411 ms; two knobs since 6c's follow-up, DECISIONS Q181; since test player 6d, Addendum 81 §5, the raw 0, 127 and 191
on the default range 0-254), read every 1 ms through the real decode and the reader's step (JOGFILE); and since release
A59 (FINDINGS Addendum 82 §2: the independent check of 6c's follow-up), the CDJ's 7.99x follow limit end to end, three
traces at 10x on a 45 s 44.1 kHz WAV of a quiet tone the checker writes (a flick slowing as the flick does, a hold let
go still turning at 10x, a forward spin: a player without the limit ends seconds from the model); in all 33 sessions the
player's states (the hand, the coast, the brake to PAUSE, the start, PLAY) in the model's order, each change within 30
ms of the model's, the track's position within 20 ms of the model's within 30 ms (the scratch's and the speed meter's
lag at a backspin's 6.75x), at the end within 25 ms (test player 6b's deck plays on at once when the top is let go:
seconds apart); the same from the ASan+UBSan and 32-bit builds, their logs the host's

### backspin.sim_arm
(l.703 until release A63)

the CDJ's VINYL rule through the player as compiled for the unit (test player 6c, FINDINGS Addendum 80 §4; the image's
player under qemu-arm): backspin_check.py passes on its 33 sessions (the 10x traces on the WAV since release A59), their
logs the host's

### knob.sim
(l.705 until release A63)

the START and STOP TIME knobs through the player (test player 6c, FINDINGS Addendum 80 §5; DECISIONS W46, Q180, and Q181
since its follow-up, Addendum 80 §10: two knobs, like the CDJ; tests/testdata/sim_knob.txt and sim_knobunit.txt +
tests/knob_check.py, the synthetic track, MDJ_SIM_PERIOD=256, beside backspin_check.py's traces): the knobs' bytes in
every record (KNOB); on an MDJ-900
(--unit 0x0d) the raw line, the three bytes and each knob's time on the CDJ's scale, when they change and at most once a
second (exactly 127 0 0: start 330 ms, stop 0 ms; 64 0 0: start 60 ms, stop 0 ms; 64 191 7: start 60 ms, stop 1411 ms:
since test player 6d, Addendum 81 §5, the default range 0-254 makes the raw 127 and 191 the CDJ's 128 and 192; 6c's
0-255 gave 329 and 1367 ms); the deck's brake and start in four PAUSE/PLAY
traces 0/60 ms (STOP at 0, START at 64), 1,411/60 (STOP at 191, VINYL SPEED ADJUST on TOUCH routing nothing on an
MDJ-900), 1,411/0 (START fully left), 1,411/60 (START back at 64), within two blocks; the same
session on a 20 s 48 kHz synthetic WAV (knob_check.py --wav48) the same ramps: they count output frames (6c's
sub-change, given its test by the follow-up: in the source's frames they were 8.8 % long); with the knobs at 191 and 127
and the settings' brake_ms 500, start_ms 250 and VINYL SPEED ADJUST on TOUCH: on an MDJ-900 the STOP knob's 330 ms brake
and the START knob's 1,411 ms start, and after a resting hand's let-go its 1,411 ms start, on an MDJ-500 (--unit 0x15)
the settings' 500/250 and, VSA on TOUCH, the let-go at once; the same from the ASan+UBSan and 32-bit builds

### knob.sim_arm
(l.707 until release A63)

the START and STOP TIME knobs through the player as compiled for the unit (test player 6c, FINDINGS Addendum 80 §5, §10;
the image's player under qemu-arm): knob_check.py passes on the knobs' session, on it from the 48 kHz WAV and on the two
units'

### stepup.sim
(l.709 until release A63)

the self-tuning's step-up line says whether the new buffer is kept (test player 6c, FINDINGS Addendum 80 §3: it said
'saved in the settings' on Sander's read-only stick, Addendum 69 §4 of the main tree; tests/testdata/sim_stepup.txt, the
synthetic track): an xrun while live (XRUN) with --settings FILE: 'stepping the buffer up to 256 x 5 (29.0 ms), to be
saved in the settings', and FILE then holds audio_periods=5; without (a --track session writes no settings): '... kept
for this run only', and nothing written; a second xrun within 10 s: no step; from the host, ASan+UBSan and 32-bit builds

### stepup.sim_arm
(l.711 until release A63)

the step-up line from the player as compiled for the unit (test player 6c, FINDINGS Addendum 80 §3; the image's player
under qemu-arm): the same lines and the settings file

### nudge.no_switch
(l.713 until release A63)

the nudge's level switch is gone (test player 6c, FINDINGS Addendum 80 §2; DECISIONS Q174, level A only): no
/tmp/mdj_nudge_level in the player's sources, nor in the image's player as built (its strings); the sims' NUDGELEVEL is
unknown to it (the nudge sim's leg above)

## VINYL switched off during a coast (test player 6c, FINDINGS Addendum 80)

### vinyloff.sim
(l.716 until release A63)

VINYL switched off during a backspin's coast, through the player (test player 6c's follow-up, FINDINGS Addendum 80 §10:
the independent check's medium; src/dj/mdj_deck.h mdj_vinyl_set; tests/testdata/sim_vinyloff.txt + tests/coast_check.py
--vinyl, --unit 0x0d, MDJ_SIM_PERIOD=256, a 20 s 48 kHz synthetic WAV (knob_check.py --wav48) and a stick whose
synthetic My Settings say JOG MODE CDJ (coast_check.py --mysetting), beside backspin_check.py's traces): a backspin
flick with START and STOP at 1,411 ms, VINYL pressed (its ladder, bank 0 at 2095, one raw record) 2.2 s in while the
platter coasts back at about 1x: the coast over within two blocks and, to the trace's end, no coast and no start ramp,
the deck playing forward in CDJ mode (6c as built: the coast went on to about 2.48 s and its end ran VINYL's start from
0.05x in CDJ mode); the same with My Settings loaded during the coast (MYSETTINGS: app_push_settings, the other way out
of VINYL mode), the load said, CDJ; and no beat packet and no PLAY in phase while the platter drives the track (6c's
app_pl_next_beat and app_sync_start, given a test by its follow-up; tests/testdata/sim_coastbeat.txt + coast_check.py
--beats, MDJ_SIM_TRACE=1, the sim's Pro DJ Link player 2 at 128 BPM): no beat due while a forward spin's coast runs
(6b's rule sent them: the platter was no longer touched) nor while a resting hand's brake runs, beats before and after
each; with BEAT SYNC on, PLAY during a backspin's coast pauses and starts nothing in phase, the PLAY after it in phase
(one line); from the host, ASan+UBSan and 32-bit builds

### vinyloff.sim_arm
(l.718 until release A63)

VINYL switched off during a coast, and no beat and no PLAY in phase while the platter drives the track, through the
player as compiled for the unit (test player 6c's follow-up, FINDINGS Addendum 80 §10; the image's player under
qemu-arm): coast_check.py --vinyl and --beats pass on its sim_vinyloff.txt and sim_coastbeat.txt sessions

## what the decoder fills first after a jump (test player 6d, FINDINGS Addendum 81)

### fillorder.host
(l.722 until release A63)

fillorder_test (test player 6d, FINDINGS Addendum 81 §1-§4; the main tree's DECISIONS Q183, Q185;
tests/fillorder_test.c, src/dj/mdj_pcm.h, src/dj/mdj_decprio.h, 19 checks since release A59; test player 6c's fill step and
urgency rule copied in the test as the before), on the host and under ASan+UBSan with leak checks, the same output, on a
WAV source it writes: [1] after a far jump, the playhead parked and then playing at an eighth of the decoder's speed: 2
s ahead, 2 s behind, ahead to 4 s, behind to 7 s and on to 20 s while the ahead side holds at most 4.5 s and a frame,
only then the rest ahead to 39 s, every frame the source's (6c: its 39 s ahead before 7 s behind); [2] the top-up: ahead
3.9 s with the behind side filling, forward; 4.1 s, behind; 4.1 s with the decoder at the top, forward without a seek;
4.5 s, behind; playing through the behind fill the ahead side never under 4 s less a back-fill step's play, each top-up
one run with one seek; [3] behind first while the playhead moves backwards, the direction from its moves (back 256
frames to 2 s backwards, further a jump, on 256 forwards, less as it was): moving back with 5 s behind and 3 s ahead,
behind first (6c: ahead), from 6 s behind on to the whole 20 s past 6.7 s, then a whole chunk at a time, not from 10 s
behind; a full window moving back gives up its newest frames for the back-fill (6c: nothing); a jump inside the window
throws nothing away; REV at 1x for 30 s from a full window, the decoder at four times the real time, no silent period
(6c: 43); [4] a far hot cue and a big backspin (8x held 0.3 s, the slow corner; 0.8 s, nominal; about 11 and 15 s back)
1, 2 and 3 s after it, through the real deck and reader feeds on farjump_test.c's model of the unit's one CPU (MP3 44.1
kHz, MASTER TEMPO off and on): 2 and 3 s after it 6c's runs out of the window, 6d's does not; 1 s after it either does,
6d no longer; [5] the refill after a far jump on that model, 6c's and 6d's figures printed: 6d's 4 s ahead and 7 s
behind and its 20 s behind sooner, the screen at least 20 frames a second, none over 40 ms; [6] (release A59, FINDINGS
Addendum 82 §2: the independent check of 6d found the 7 s behind unpinned) the thresholds as mdj_pcm_init sets them: 4,
4.5, 7 and 6.7 s at 44.1, 48, 96 and 192 kHz, each at most its side's margin (at 192 kHz behind_lo and rev_from 5 s);
since test player 6f (FINDINGS Addendum 85; DECISIONS Q199, Q203; 25 checks) [7] [4]'s backspins under the urgency rules
A, B and N, without and with 4 s kept before the hot cue (copied into the window at the jump, 12 instructions' worth a
frame copied on the model): with them no silent period 1, 2 or 3 s after the jump under every rule, both corners, MASTER
TEMPO off and on; without them B no worse than A 2 and 3 s after; [8] [5]'s refill under A, B and N, without and with
the 4 s: the screen in the first 2 s at least as fast under B as under A and under N as under B, the decoder urgent no
longer, with the 4 s 4 s ahead and 7 s behind sooner under every rule and the screen no slower, at least 20 frames a
second and none over 40 ms; [9] after a load (the CUE point and eight hot cues, playing) every pre-roll whole in the
background with the screen at 28 frames a second or more, the before parts the source's; a hot cue moved: its pre-roll
alone rebuilt, the other eight slots untouched; since test player 6f2 (FINDINGS Addendum 86; DECISIONS Q215, Q217; 36
checks; a silent period now an underrun or the silent stop's hold) [3]'s and [7]'s runs with the silent stop, [4] on the
engine's path before it (the window's glue switched: 6c's and 6d's fill orders compared on the stutter they were written
for); [7] rule U too: where its backspins run out, every silence the silent stop's (no underrun, no stretch backwards
between two silences under 0.8 s of the track, no re-centre asked and the decoder at its background level while it
holds); [8] U's screen in the first 2 s at least as fast as B's, its decoder urgent no longer; [10] the silent stop:
backwards into the window's lowest frame every frame the source's, the last 128 faded out to it, then held silent there
(no underrun, no re-centre), held while less than 0.8 s is decoded below, backwards again from 0.8 s with the sound
faded back in over 128 frames, forwards from the held frame faded in, a jump ending the hold, the 4-tap and the 16-tap
paths; the track's start's hold unchanged; through the deck on [4]'s model under U the backspins 1 s after a far hot cue
without a store: no underrun and no stretch under 0.8 s (before 6f2: underruns and a back-fill chunk's 0.2 s bursts); a
render call whose last frame is the window's lowest: held from the next call on, no underrun (the clamp after the loop,
both interpolators)

### fillorder.x32
(l.723 until release A63)

fillorder_test as a 32-bit binary passes, its output the host's (test player 6d, FINDINGS Addendum 81 §1-§4)

### fillorder.arm
(l.725 until release A63)

ARMv5 fillorder_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's
(test player 6d, FINDINGS Addendum 81 §1-§4)

### fillorder.sim
(l.727 until release A63)

a far hot cue, a big backspin 1, 2 and 3 s after it, then reverse play from a whole window, through the player (test
player 6d, FINDINGS Addendum 81 §1-§2; tests/testdata/sim_fillorder.txt + tests/fillorder_check.py, a 100 s synthetic
WAV and a synthetic backspin trace (fillorder_check.py --make), --unit 0x0d, MDJ_SIM_PERIOD=512, MDJ_SIM_TRACE=1): three
times a far jump back to 5 s, then hot cue A (about 60.1 s, outside the window) and 1, 2 and 3 s after it the backspin
(8x held 0.3 s, about 11 s of track back): each starts after the jump, goes back at least 9 s, and no window underrun
while it runs (the sim's decoder, six steps a block, back-fills faster than any backspin: 6c's player passes this part
too; the unit's timing is fillorder_test's [4]); then REV for 40 s from about 72 s, the window whole: at least 35 s back
and no window underrun (6c's player: 37 underruns under its full window's bottom); since test player 6f2 (DECISIONS
Q215) a silent stop's hold counted as silence too, in the backspins and in REV; from the host, ASan+UBSan and 32-bit
builds

### fillorder.sim_arm
(l.729 until release A63)

a far hot cue and a big backspin after it, then reverse play, through the player as compiled for the unit (test player
6d, FINDINGS Addendum 81 §1-§2; the image's player under qemu-arm): fillorder_check.py passes on its sim_fillorder.txt

### silentstop.sim
(l.731 until release A63)

the silent stop through the player (test player 6f2, FINDINGS Addendum 86; Sander's decision of 2026-12-04, DECISIONS
Q215; tests/testdata/sim_silentstop.txt + tests/fillorder_check.py --stop, fillorder_check.py --make's 100 s synthetic
WAV, --unit 0x0d, MDJ_SIM_PERIOD=512, MDJ_SIM_FPS=30, MDJ_SIM_TRACE=1): the stick pulled with the window round 50 s
(nothing more decoded), REV at 1x: the silent stop at the window's lowest frame + 1 when the playhead gets there (within
two blocks), held there silent, traced every block until REV 0 and nowhere else, no window underrun from the pull to the
end (no re-centre asked); forwards again from the held frame, a second later 0.9-1.1 s on; the per-frame record
(MDJ_SIM_FPS=30) counting the held renders through the hold; from the host, ASan+UBSan and 32-bit builds; and the host
build's self-check against the sequential decode (MDJ_SIM_REF: fillorder_check.py --ref's file) holding through the hold
and its fade back in at a 64-frame period, where the fade reaches into a block played plainly at 1x (the sim leaves
blocks held or fading out of its comparison: a gain, as a ramp is)

### silentstop.sim_arm
(l.733 until release A63)

the silent stop through the player as compiled for the unit (test player 6f2, FINDINGS Addendum 86; the image's player
under qemu-arm): fillorder_check.py --stop passes on its sim_silentstop.txt

### source.decoder_margins
(l.735 until release A63)

the decoder thread judges its priority by the window's margins since test player 6d (FINDINGS Addendum 81 §3; a check of
the player's source: dec_thread, which only the unit's device path runs — the sim pumps the decoder itself, and
fillorder_test's model calls the rule with the same fields): mdj_decprio_update gets the window's ahead_lo, ahead_hi,
behind_lo and its reading of the playhead's direction (6c's call passed the near margin)

## the audio thread never prints (release A59, FINDINGS Addendum 82)

### aulog.host
(l.738 until release A63)

the real-time audio thread never calls stdio: its lines go to the main loop (release A59, FINDINGS Addendum 82 §3; test
player 6c's report, Addendum 80 §6: musl's stdio lock has no priority inheritance, so a lower thread inside a print
could hold the SCHED_FIFO audio thread up; tests/aulog_test.c, src/common/mdj_aulog.h, src/mdj_player.c included whole, 17
checks since the round's third step: [4] a crash writes the ring's lines out after the mute, FINDINGS Addendum 82 §19;
18 since test player 6f2, FINDINGS Addendum 86: [2] run with a per-frame record going all along, the audio thread's
renders counted and its own getrusage once a second, app_fr_ru), on the host and under ASan+UBSan with leak checks: [1]
the ring: lines taken once and in order, a full ring refusing at once and counting, the count said once, a long line cut
with its newline, one producer and one consumer thread over 20,000 lines none lost but those counted; [2] the player's
own audio_thread on a stand-in PCM and mirror (open, close and ioctl of their paths answered by the test: a queue paced
at 8x, an xrun, a failed write, a refused geometry, a node the device guard refuses), driven as the main loop drives it
— its start, a timed key, live, an xrun, live, the step-up (the guard's refusal, the reopen failed and tried again, then
done), live, 6 periods refused, live, a failed write (since release A64 opened again at once, and live: the thread ended
there before), its summary: no stdio and no allocator call on its thread (each counted by thread), every line written by
the main loop's own app_au_take, in the order made, in the words of before (perror's for the failures; the latency
line's 'queued N fr)' without the old stray 0); [3] the main thread's lines printed at once; 21 checks since release
A60's review (its low L2): [2] the grant kept in the audio thread's word (1), nothing said; [5] its SCHED_FIFO refused
(EPERM, the stand-in's answer to thread_prio_audio on a thread standing in for the audio thread): the refusal kept in
the word, no stdio and no allocator call on that thread, and the main loop's own app_au_rt_say says it once, never the
audio thread; 23 since test player 6g's fix round (its independent check's L5, FINDINGS Addendum 90 §11): [4] the same
child with a line also said under the deck lock (the player's app_mx_lock and app_fprintf: buffered, the lock held at
the crash): that line after the ring's three, written by the crash handler (app_au_crash); and, once the audio thread
has ended, the deck lock's holder record clear, nothing waiting in its buffer (the test's own locks taken with the real
calls, not through the player's deck-lock wrappers: through them [5]'s line was lost under qemu-arm, the round's second
trimmed run's one new failure); 24 since test player 6h (FINDINGS Addendum 91 §4, 6g's fresh look's L-b): the main
loop's pass also runs its readers of the words the audio thread writes (app_out_lead, app_audio_step: au_lat_frames,
au_periods_now, au_xrun_seq) every pass, and app_audio_step saw the xrun and said so on this thread

### aulog.x32
(l.739 until release A63)

aulog_test as a 32-bit binary passes, its 24 checks since test player 6h (FINDINGS Addendum 91 §4: the main loop's
readers each pass), 23 since test player 6g's fix round (21 since release A60's review, its low L2; 18 since test player
6f2; release A59, FINDINGS Addendum 82 §3, §19)

### aulog.arm
(l.741 until release A63)

ARMv5 aulog_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 24 checks since test
player 6h (FINDINGS Addendum 91 §4: the main loop's readers each pass), 23 since test player 6g's fix round (21 since
release A60's review, its low L2; 18 since test player 6f2; release A59, FINDINGS Addendum 82 §3, §19: the ring's
acquire loads and release stores through src/atomics_mt.c's helpers, as the player's)

### aulog.ring_tsan
(l.743 until release A63)

the audio thread's hand-off under ThreadSanitizer (release A59, FINDINGS Addendum 82 §3; aulog_test --ring: [1] alone,
its 4 checks, one producer and one consumer thread over 20,000 lines), race-free with NO suppression (run with the
address space's randomisation off where the host's kernel needs it for TSan: setarch -R)

### source.audio_lines
(l.744 until release A63)

what the audio thread says is printed for it (release A59, FINDINGS Addendum 82 §3, §19). The thread itself never prints
(SAFETY D5: clang.audio_thread follows all it calls); its lines wait in a ring, and are lost if nobody takes them. So
app_au_take, which the main loop alone may call, does it once a pass (`pass.$k`), and twice in app_shutdown, the second
time for the thread's last lines. And in a crash the handler takes them: the start installs it through app_crash_install
alone, which sets mdj_crash_flush to app_au_crash first (aulog_test [4] runs the handler).

The headers that print by themselves, mdj_audio.h and mdj_devguard.h, are given app_au_say for it before they are read.
That needs no check here: without it clang.audio_thread finds their fprintf on the thread's way, and one that comes too
late is a macro defined twice (clang.warnings).

## a track's end, the deck lock, the stick's failed writes (release A59, FINDINGS Addendum 82)

### trackend.sim
(l.747 until release A63)

a track whose last MP3 frame does not decode (synth_caseD_lame.mp3 cut 200 B short) ends where the decoder found its
end, through the player (the efficiency review of the release round: before, the clock held one frame short of the
index's end with the window missing every period, the decoder re-centring at nice -5 and the deck never ending;
tests/testdata/sim_end.txt, MDJ_SIM_TRACE=1): 'end of track' once and no window underrun; from the host, ASan+UBSan and
32-bit builds

### trackend.sim_arm
(l.749 until release A63)

a track whose last MP3 frame does not decode ends where the decoder found its end, through the player as compiled for
the unit (the image's player under qemu-arm; tests/testdata/sim_end.txt): 'end of track' once and no window underrun

### noinline.host
(l.751 until release A63)

the player's shared helpers stay out of line in the host, ASan+UBSan and 32-bit players (the efficiency review's eff-06,
DECISIONS Q193; FINDINGS Addendum 82 §9; tests/noinline_check.py: each of the 33 helpers it made
__attribute__((noinline,unused)) static (30 names since release A63's second step, DECISIONS Q290: its four clock
readers are one, mdj_now.h's mdj_now_us; 55 since release A65, FINDINGS Addendum 108) has a function of its own, a local
FUNC symbol, in the binary's symbol table; before it 8, 16 and 6 of the 33)

### noinline.arm
(l.752 until release A63)

the player's shared helpers stay out of line as compiled for the unit (eff-06, FINDINGS Addendum 82 §9;
tests/noinline_check.py on the object of the image's own compile of src/mdj_player.c, PLAYER_ARM_C, which the image's
link takes: the linked player is stripped): all 33 (30 names since release A63's second step: the four clock readers
one, mdj_now_us; 55 since release A65; before it 5)

### decksnap.host
(l.753 until release A63)

the UI's copy of the deck leaves out the keylock's 32 KB staging block (the efficiency review's eff-07, DECISIONS Q195;
FINDINGS Addendum 82 §9; tests/decksnap_test.c: the player's own app_draw, the synthetic track loaded): after a frame
the copy's kl_src is as allocated and every other byte the deck's, 2 checks, host and ASan+UBSan with leak checks

### decksnap.x32
(l.754 until release A63)

decksnap_test as a 32-bit binary passes, its 2 checks (eff-07, FINDINGS Addendum 82 §9)

### decksnap.arm
(l.756 until release A63)

ARMv5 decksnap_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 2 checks (eff-07,
FINDINGS Addendum 82 §9; the deck as the unit lays it out)

### lockalloc.host
(l.758 until release A63)

nothing is allocated or freed while the deck lock is held (the ninth review's player-1, DECISIONS Q49, Q57, Q157, Q196;
FINDINGS Addendum 82 §10; SAFETY D5; tests/lockalloc_test.c: the player with its deck lock held and its allocator calls
counted per thread, malloc to munmap and a thread's start and join): the paths its verifier named, one by one ([0] the
hooks count and reach the player; [1] a track unloaded by the next load and at the end; [2] the LINK library arriving
over the one browsed, and unchanged; [3] the stick pulled with its library; [4] the drain's BROWSE into a playlist,
BACK, SORT, BACK and MENU out of the LINK player's list (since test player 6i, FINDINGS Addendum 96 §1: BACK twice to
the source's top, BROWSE into TRACK, SORT, BACK and MENU staying on the LINK player's stick, USB leaving it); [5] the
LINK player falling silent (since 6i: the source stays, the library kept, a probe unanswered makes it LINK LOST); [6]
since release A59's fourth step (FINDINGS Addendum 82 §23), the playlist's index not allocated: BROWSE refused, its
no-memory line said with the lock let go; [7] since test player 6g (FINDINGS Addendum 90 §2; DECISIONS Q199's second
item), the main loop's lines made with the deck lock held written once it is let go, and no stdio print with the lock
held anywhere; [8] since test player 6i (FINDINGS Addendum 96 §6), no library sorted with the deck lock held over
[2]-[6], qsort hooked as the allocator is: 17 checks, 16 before 6i, 12 before 6g), then two synthetic sessions through
the player's own main (sim_session.txt, sim_cues.txt: its shots, hot cues and memory cues, the load and the unload): no
allocator call under the lock, host and ASan+UBSan with leak checks

### lockalloc.x32
(l.759 until release A63)

lockalloc_test as a 32-bit binary: no allocator call under the deck lock, its 17 checks (16 until test player 6i, 12
until 6g) and the two synthetic sessions (player-1, FINDINGS Addendum 82 §10)

### lockalloc.arm
(l.761 until release A63)

ARMv5 lockalloc_test as compiled for the unit, a static ARM EABI binary under qemu-arm (the deck lock and zig's
allocator as the unit has them): no allocator call under the deck lock, its 17 checks (16 until test player 6i, 12 until
6g) and the two synthetic sessions (player-1, FINDINGS Addendum 82 §10)

### stickmount.host
(l.763 until release A63)

the stick fixes without a library (the ninth review's stick-1 and stick-2, DECISIONS Q49, Q196; FINDINGS Addendum 82
§11; tests/stickmount_test.c --synthetic: the player in its sim mode, its rename, access and fsync answered as a FAT the
kernel sets read-only mid-write and as a pull mid-write): [1] a settings replace not known to be on the stick is a
failed try, the change pending, three tries 10 s apart and the WRITE ERROR toast, written once the fsync works; [2] the
kernel's read-only flag during a settings write ends the tries at once: the READ-ONLY toast, no rename in 120 s of the
device loop's flush, the shutdown's flush, nor after the long-EJECT remount; [3] during a cue write: write-back off at
once and the READ-ONLY toast, no write at the next edit; the player asking the kernel (a write access to the stick's
folder) — 13 checks, host, ASan+UBSan with leak checks and 32-bit

### stickmount.arm
(l.765 until release A63)

ARMv5 stickmount_test --synthetic as compiled for the unit, a static ARM EABI binary under qemu-arm: stick-1 and stick-2
without a library, its 13 checks (FINDINGS Addendum 82 §11)

### stickmount.real
(l.769 until release A63)

the stick fixes through the mounts (stick-1, the eighth review's critic-2, DECISIONS Q49, Q54, Q196; FINDINGS Addendum
82 §11-§12; tests/stickmount_test.c STICK, the sticks made in its work folder with MDJ_REAL's export linked in): [4] the
kernel's flag on a mounted stick ends its tries, and a re-insert writes the next change; [5] the MDJ-900 (0x0d): K1's
MDJ_KEYMAP.txt (a key, PLAY moved, PITCH=, JOG=, ROTATE=, BROWSE_DIR=, LED_PLAY=) in force, K2 with no file read with
the unit's measured defaults (every key, PLAY and CUE on their measured buttons, PITCH=, JOG=, ROTATE=, the directions,
the LED map: HARDWARE-ABI, 2026-11-16), K3 with JOG= alone that and the defaults, K1 again its file; [6] the MDJ-500
(0x11), whose defaults have no PLAY and CUE: after K4's file, K2 keeps K4's PLAY and CUE and puts the rest back to the
defaults, K5's PLAY=- unmaps PLAY and CUE stays — 13 checks, host, ASan+UBSan with leak checks and 32-bit

### stickmount.real_arm
(l.771 until release A63)

ARMv5 stickmount_test STICK as compiled for the unit, under qemu-arm: stick-1 through the mounts and critic-2 on the
MDJ-900 and the MDJ-500, its 13 checks (FINDINGS Addendum 82 §11-§12)

### lockalloc.real
(l.773 until release A63)

nothing is allocated or freed while the deck lock is held in the real stick's sessions (player-1, FINDINGS Addendum 82
§10; tests/lockalloc_test.c --sim): LINK (sim_link.txt: the other player's stick served on loopback, its library
fetched, browsed and fetched again unchanged, a track streamed from it, UNLINK), USB (sim_usb.txt on the stick layout:
pulls with the library, re-inserts, loads) and the MDJ-900's buttons (sim_900.txt: BROWSE into the playlists, BACK,
MENU, SORT, loads, through the drain): no allocator call under the lock and, since test player 6i (FINDINGS Addendum 96
§6), no library sorted with it held (the LINK session's library was, as it arrived: the second unit's xrun), host,
ASan+UBSan with leak checks and 32-bit

### lockalloc.real_arm
(l.775 until release A63)

the same three sessions through ARMv5 lockalloc_test as compiled for the unit, under qemu-arm: no allocator call under
the deck lock (player-1, FINDINGS Addendum 82 §10), no library sorted with it held (test player 6i)

### diag.host
(l.778 until release A63)

the first-boot diagnostics leave cpuinfo_cur_freq unread (DECISIONS Q45: on the unit's 2.6.31 its read runs the kernel's
rate check, as for the report tool; FINDINGS Addendum 82 §13; tests/diag_test.c: src/dj/mdj_diag.h's sysfs reader on a
cpufreq folder made as the unit's, its fopen counted by path): the other attributes listed with their values,
cpuinfo_cur_freq neither opened nor listed, in the folder and in a subfolder, 3 checks, host and ASan+UBSan

### diag.x32
(l.779 until release A63)

diag_test as a 32-bit binary passes, its 3 checks (DECISIONS Q45, FINDINGS Addendum 82 §13)

### diag.arm
(l.781 until release A63)

ARMv5 diag_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 3 checks (DECISIONS Q45,
FINDINGS Addendum 82 §13)

## the scripts, the delivery, mdj_netd's process list (release A59, FINDINGS Addendum 82)

### scripts.parse
(l.786 until release A63)

every shell script in the project parses with the gate machine's shells (DECISIONS Q68 (1); FINDINGS Addendum 82 §16;
tools/shparse_check.py: a file named *.sh, or one whose first line names sh, bash, dash or ash, .git and __pycache__
left out: 35, the counts pinned (24 under bash -n, 11 under dash -n: a walk that stopped finding scripts fails; Fable's
second opinion on A59, its F4); a script whose first line names bash under bash -n, every other one, the two rc.local
blocks included, under dash -n, Ubuntu's /bin/sh, called by name; release A58's finish script, which never parsed under
bash 5.2, fails it; on the public copy, which leaves out maint/ and its four bash scripts (the backup's and the room
search's three), 31, 20 under bash -n and 11 under dash -n: the copy is told by release/check_pins.py's marks
(verify.sh's public_copy(): no STATUS.md, HANDOVER.md, docs/DECISIONS.md or maint/, and a THIRD-PARTY.md at its top;
release A60, FINDINGS Addendum 87 §8; the last mark since release A65, when both trees got the guide that was the mark
before); every other tree is held to 35; since release A64, with the three of tools/oldkernel/, 38, 26 and 12, and the
public copy 34, 22 and 12; since release A65 41, 28 and 13, and the public copy 36, 24 and 12)

### scripts.parse_box
(l.788 until release A63)

the boot path's four shell scripts also parse under the box's own BusyBox 1.15 ash (DECISIONS Q68 (1); FINDINGS Addendum
82 §16; tools/shparse_check.py --busybox: mdj_addon.sh, mdj_logger.sh, mdj_checker.sh and checker_wrapper.sh, each as
busybox sh -n from the stock rootfs this run unpacked, under qemu-arm; a boot script not found fails; the counts pinned
as in the leg above, the public copy's too), and its selftest: 7 planted scripts, each refused by the shell its rule
names and no other (the A58 apostrophe under bash; an array, process substitution, a function and two ifs left open, one
in a block without a first line and one in a script found by its first line alone, under dash; $(( )), which dash takes,
under the box's ash), and 3 clean ones passed, each under the shell its first line names

### release.finish
(l.790 until release A63)

release/finish_release.sh's delivery zip always unpacks to mdj/, and the clearing log's header names the run's own date
(DECISIONS Q68 (2), (3); FINDINGS Addendum 82 §16; release/finish_test.sh: the script run on a copy of this tree in a
folder named otherwise, stand-in images pinned there, check_pins stubbed): 24 bad cases refused with no log written and
no delivery made (a FAIL or skip line, verify exit 1 or none, a done line with a failure or a skip, a PASS line naming
another image or gone, an image one byte off, check_pins failing, the tree changed, no manifest, a bad LOG_NAME or
DELIVER_DIR, no fifth argument, and since this step a run without its time file or without its end); the good run
finished with the header's date the run's (2026-11-14, its time file's start, not the finish's day), every zip entry
under mdj/, exactly the tree's files, no .git or caches, SHA256SUMS right; a run past midnight names both days: 31
checks

### netd.procs
(l.792 until release A63)

mdj_netd finds the player on the stock kernel's /proc, which has no /proc/PID/comm (DECISIONS Q96; FINDINGS Addendum 82
§18: on the unit its RESTART found no player and its beacon said player=0, FINDINGS Addendum 61 §1; it reads
/proc/PID/stat now): the host build under tests/nocomm_shim.c (LD_PRELOAD: an open of /proc/.../comm fails ENOENT, as on
2.6.31) names the player's pid in its beacon and SIGTERMs it on RESTART (netd_test.py --nocomm, after the whole suite),
and so does the ASan+UBSan build (--nocomm-only)

### netd.procs_x32
(l.793 until release A63)

mdj_netd as a 32-bit binary reads the process list as the stock kernel offers it (DECISIONS Q96; FINDINGS Addendum 82
§18; a static build takes no LD_PRELOAD: netd_test.py --nocomm-trace runs it under qemu-i386's -strace): its beacon
names the player, RESTART SIGTERMs it, and the trace shows the list read through /proc/PID/stat, the player's among
them, and no /proc/PID/comm opened

### netd.procs_arm
(l.795 until release A63)

the image's mdj_netd (ARMv5, under qemu-arm's -strace) reads the process list as the stock kernel offers it (DECISIONS
Q96; FINDINGS Addendum 82 §18): its beacon names the player, RESTART SIGTERMs it, the trace shows /proc/PID/stat read,
the player's among them, and no /proc/PID/comm opened

## the library's names, the diagnostics (release A59, FINDINGS Addendum 82)

### library.pins_self
(l.800 until release A63)

tests/libpin.py's selftest (DECISIONS Q85; FINDINGS Addendum 82 §17, §23: the release's second independent check's low):
value(), through which every leg gets the library's values, hands out each of the export's 13 pinned values, refuses
each one character off, and hands out none from the export with one byte changed — 14 cases, counted as they run
(before, a pin check that stopped comparing passed the selftest, and no leg ran it)

### library.scan_self
(l.801 until release A63)

tests/libscan.py's selftest (DECISIONS Q85; FINDINGS Addendum 82 §22, §26; Addendum 87 §13, §17): 36 plants, each a kind
of the library's terms chosen from the export by rule (none written in the tree), one in each of the gate's folders and
more — track A's title and artist in a leg's pattern, the library's size, track B's artist, track C's file name with its
extension and track A's without, a title run together in a file name and one in capitals with underscores, an album of
the three tracks', a playlist's name, the button checker's title prefix, an artist and an album of rows the gate does
not use (the album in vendored code), a title in a file that is not text, a file name in UTF-16 from an odd byte, a term
written without its accents, and one with a letter beyond Latin-1 in UTF-16 — each reported at its file and line, and
nothing else; since Fable's second opinion on A59 (its F3) two in a path, a file named after track A's file (its lines,
which hold track B's title, not read) and a folder named after track B's artist, each reported once at the folder above
it, never by its path; since release A60's third step (the public export's independent check, its H1 and M2) eleven
more, each chosen so that only its new rule finds it: a name of the rows the gate uses and one of another row split over
a line break (each reported at its two lines), the library's size next to an underscore and in a file's name (reported
at the folder above it), a name with an ampersand written 'and', one with the word 'and' written as an ampersand, one
with 'feat.', 'ft.' or 'featuring' written as another, one without its apostrophe, and track B's title %-escaped, track
C's title in HTML entities and track A's album in backslash-u escapes; and 18 checks of its rules: a gate tree with no
term reports nothing; the documents and the player's own sources are not the gate's; the size's digits within a longer
number are not the size; a term allowance passes in any case and counts as used; one of a row the gate uses fails the
scan; a line allowance passes in its own file, and the same line in another file or with a character more is reported;
an unused allowance fails; a missing gate folder fails; the export one byte off is refused; the terms' counts by kind
are the pinned ones; the pins are libpin.py's; none of its output names a planted term or the size; and since release
A60 (FINDINGS Addendum 87 §8) the public copy: there (no STATUS.md, HANDOVER.md, docs/DECISIONS.md or maint/, and a
THIRD-PARTY.md at its top) the line allowances of the files the export redacts are withdrawn (track A's file as a
manifest names it: allowed in the full tree, a hit there, its allowance not reported unused; another file's line
allowance still passes and counts as used), and a tree missing any one of those marks is the full tree, every allowance
holding; and since release A60's third step the size's rule on made-up sizes (its groups of three with a comma, a point,
a space, a no-break, narrow or thin space, an apostrophe or an underscore between them, the Indian grouping above five
digits, next to an underscore, in a file's name, over a line break: the size; within a longer number or grouped number,
after a decimal point, in hex or in a word: not) and a name's words on two lines with another word between them not a
hit, an allowed name passing split over a line break; and since release A60's fourth step (the export's second check,
its C2-M2 and C2-L1-L5; FINDINGS Addendum 87 §17) seven plants more, each found only by its new rule — the longest name
with an '&' written with 'x', track A's title with a soft hyphen inside a word, track B's title hyphenated over a line
break (reported at its two lines), track B's artist with an empty markup pair inside a word, track C's title in C's
octal escapes, the longest term with an accented letter double-encoded, the library's size in hex — and five checks more
on a made-up library: a credit's connectors ('&' as 'x' or 'vs', 'vs.' as '&', 'x', 'and' or its long form, 'x' as '&'
or 'vs.', an inner 'and' as 'x') and an apostrophe added found, a word left out or another between not; a soft hyphen or
a zero-width space inside a word, markup around, between or inside words, a written backslash-n, octal escapes and
double encoding found, a word hyphenated over a line break and a name split inside markup there at their two lines; the
size in hex, with an ordinal's or a C literal's letters, a figure or punctuation space, a middle dot or two spaces
between its groups, in fullwidth digits and wrapped after its separator, but not a longer hex number, a word after it or
its decimal digits after 0x; a name over two folders of a path reported at the folder above the first; the readers'
modules the standard library's and a folder holding html.py and a json/ told (each run refuses then) — 59 cases, counted
as they run

### library.scan
(l.802 until release A63)

the gate's own files name nothing of Sander's library (DECISIONS Q85: the gate's checks in neutral wording; FINDINGS
Addendum 82 §17, §22; tests/libscan.py, the release's second independent check's medium): every title, artist, album,
playlist and file name of the export (read at run time, never written in the tree; their counts by kind pinned) and the
library's size, searched in verify.sh, setup.sh, release/, tools/ (the gate VM's lock tools among them, tools/gatevm/
since release A60: maint/gatevm/ before), firmware/ (its vendored code too), player/tests/, player/bench/ and
player/gen/, and the terms in every one of their files' paths too (its folders' names and its own: Fable's second
opinion on A59, its F3) (a term in any case, without its accents, with any punctuation between its words or run
together; since release A60's third step, FINDINGS Addendum 87 §13, also over a line break, in its other spellings (an
ampersand or 'and', 'feat.', 'ft.' or 'featuring', no apostrophe) and in %-escapes, HTML entities or backslash-u
escapes, and the size with its groups of three separated, next to an underscore and in a path; a file that is not text
read as UTF-8, Latin-1 and UTF-16), are found nowhere but in its allowances, each pinned by a keyed sha256 and each
still used: 19 terms that are words of the gate's own text (everyday English words and phrases, a year, the software's
name; never one of a row the gate uses) and 17 lines (the private inputs' two manifests, the documents' gallery's two
shot names, a vendored credit line); on the public copy (release/check_pins.py's marks; release A60, FINDINGS Addendum
87 §8) the 16 lines of the manifests and the gallery, which the export redacts, are withdrawn, so a name left on them is
a hit: 19 terms and 1 line, each still used (not pinned: what else a tree with those marks holds, the public copy for
the scan as for check_pins.py); a hit is named by its file and line alone, a named path by the folder above its first
named part (since release A60's fourth step a name over two of its names at the folder above the first of them; and
every line, path and file is also read in its other writings, a credit's other connectors and an added apostrophe found
as the name: FINDINGS Addendum 87 §17)

### private.self

tools/gate_private.py keeps the names of the owner's library out of what a failed check prints, and finds a file that
holds one: tried with names taken from the export as it runs, none of which it prints. A copy that keeps the times of
what it was made of (cp -a) is found too; one that goes by itself between two looks is not, but what takes its place is.
And nine sources with and without a fixed name are told apart.

### stickmount.diag
(l.804 until release A63)

the first-boot diagnostics on a stick the player cannot make writable (the release's second independent check's low on
app_diag; FINDINGS Addendum 82 §23; tests/stickmount_test.c --diag: MDJ_DIAG on a write-protected FAT, its read-write
remount refused EACCES, the mount read-only to a write access and to a mkdir): [7] the dump stops at the failed remount,
logged and drawn, nothing made and MDJ_DIAG kept; the stick is not taken for a FAT the kernel set read-only (no stick-1
line, its settings and cue writes still on); a later settings change is tried three times and ends with the READ-ONLY
toast — 4 checks, host, ASan+UBSan with leak checks and 32-bit (before: the remount's result ignored, the dump on to its
first new folder, then stick-1's line, writes off until a re-insert and the settings left pending without a word: 3 of
the 4 fail)

### stickmount.diag_arm
(l.806 until release A63)

ARMv5 stickmount_test --diag as compiled for the unit, a static ARM EABI binary under qemu-arm: the first-boot
diagnostics on a stick the player cannot make writable, its 4 checks (FINDINGS Addendum 82 §23)

## the panel's refresh, the cue pre-rolls, the jump plan (test players 6e to 6f2, FINDINGS Addenda 84 to 86)

### refresh_retry.host
(l.812 until release A63)

the panel's refresh measured again when the start's measurement was refused (test player 6e, FINDINGS Addendum 84;
Sander's decision of 2026-12-01, DECISIONS Q202, which changes Q130's 'If the measurement fails, it keeps the 40 ms';
tests/refresh_retry_test.c: src/common/mdj_fb.h's mdj_fb_refresh_retry and mdj_fb_refresh_pass and src/dj/mdj_deck.h's
mdj_deck_still against the model of the stock kernel's FBIO_WAITFORVSYNC and of the main loop, its 33 checks since test
player 6f, host and under ASan+UBSan, the same output; since the independent check's fixes also Sander's decision of
2026-12-03, DECISIONS Q205: only in the first 5 minutes): [1] the start's twelve waits and every retry refused while the
unit is busy (its waiter up to 10 ms late), the first retry 5 s after the start's measurement and each next 5 s after
the last, one pass a frame, ten judged as one set by Q136's rule unchanged (a waiter 2-6 ms late refused on every retry;
a latched first wait 1-4 ms late, taken for an edge, never taking a set short), the first retry once the unit is quiet
taken, its line the start's wording after 'retry N, S s after the start'; a start taken: no retry; Q136's range and
spread on the retry's own path (a 26 ms panel refused on every retry, 15 and 25 ms taken, 14.999 and 25.001 refused; one
refresh 2 ms over the rest taken, 2.001, 2.5 and 3 ms refused); [2] no wait in a look that finds a track playing or a
transport key pressed since the look before, a set a track interrupts dropped, the next only 1 s after the look that
found it stopped; a PLAY landing during a set's tenth pass, left playing or tapped within the pass, keeps that pass out
and the set unjudged; a CUE tap begun and ended between two looks drops the set; [3] a pass, a track loaded and paused:
at most 3 waits, one whole refresh, kept by the next look, at most two refreshes + 1 ms + the last wake-up (at most 40
ms at the first unit's 18.68 ms; with the unit busy, the waiter up to 10 ms late, at most 48.5 ms); 2,000 retries at
random 15-25 ms panels and phases, half with every latched first wait 1-3 ms late: every one taken drawn again at least
the true refresh; [4] the median + 2 ms and the 33.3 ms gate from the frame after the set is judged, no frame into the
buffer on show or about to be latched; [5] a timeout, a signal, an error, an answer of 0 or 11 final at the start and in
a retry's pass, its line naming the wait of a pass of 2 or 3; [6] the first 3 retries refused logged in full, the rest
only counted; [7] the minute's line: taken at the start or on retry N, not taken yet after N retries, not taken after N,
none after the first 5 minutes, not measured; each line at its widest fits the player's buffers, MDJ_FB_LINE_FULL and
MDJ_FB_LINE_BRIEF; [8] mdj_deck_still: a loaded paused deck still; playing, a CUE preview, a hot cue, VINYL's ramps (and
a ramp on its own), SLIP PAUSE, a hand on or resting on the platter, a coast, a backspin, the frame search and SEARCH
not; [9] no pass begun later than 300 s after the start's measurement, by the loop's time or the clock, a set begun then
dropped, one line saying the retries ended and how many, the minute's line saying so, the 40 ms pace kept: the unit busy
throughout, a track playing across the limit, a 26 ms panel, the limit to the microsecond; since test player 6f (6e's
last check, low 1; 33 checks) no set judged after the limit either: a set whose tenth pass began 10 ms before it dropped
at the look after it, the 40 ms pace kept (6e judged it there and could switch the pace after the 5 minutes), one whose
look came 150 ms before it judged and taken, one whose look's loop time was before it but the clock after it dropped

### refresh_retry.x32
(l.813 until release A63)

refresh_retry_test as a 32-bit binary passes, its 33 checks (32 until test player 6f), its output the host's (test
player 6e, FINDINGS Addendum 84)

### refresh_retry.arm
(l.815 until release A63)

ARMv5 refresh_retry_test passes as compiled for the unit, a static ARM EABI binary under qemu-arm, its 33 checks (32
until test player 6f), its output the host's (test player 6e, FINDINGS Addendum 84)

### source.refresh_retry
(l.817 until release A63)

the panel's refresh is measured again only through app_fb_retry (test player 6e, FINDINGS Addendum 84; DECISIONS Q202; a
check of the player's source: refresh_retry_test runs mdj_fb_refresh_retry and mdj_deck_still themselves in the four
builds, and that the main loop asks once a frame, right behind its flip, is `pass.$k`'s): app_fb_retry reads
mdj_deck_still and the transport keys' count (ev_seq: since the independent check's fixes a key pressed between two
looks drops a set too) under the deck lock, and lets the lock go before the line that calls mdj_fb_refresh_retry, the
player's one call of it; and the two line buffers have the sizes refresh_retry_test [7] fits the widest lines to
(app_fb_retry's MDJ_FB_LINE_FULL, app_fb_log's MDJ_FB_LINE_BRIEF). Each of these statements is held whole, with nothing
between them (the plants of FINDINGS Addendum 85)

### preroll.host
(l.818 until release A63)

the cue pre-rolls keep 4 s before the CUE point and each hot cue (test player 6f, FINDINGS Addendum 85; Sander's
decisions of 2026-12-01, DECISIONS Q199's first item and Q203's second; tests/preroll_test.c, src/dj/mdj_pcm.h, 20 checks
since test player 6f2, 23 since release A60's review), on the host and under ASan+UBSan with leak checks, the same
output, on a WAV it writes and ten copies of tests/testdata/synth_caseA.mp3 end to end: [1] the part before a point 4 s
at 44.1 and 48 kHz, capped in bytes at 48 kHz's 4 s above (2 s at 96 kHz, 1 s at 192 kHz), the part from the point on as
before, the VINYL lights' 12 s at most the behind margin; [2] a far jump onto a hot cue whose pre-roll is whole: one
step copies it (no seek, nothing decoded), the window exactly 4 s and 8 frames before the point to 0.544 s after it,
every frame the source's, then forward first as after any far jump; on the MP3 the copied frames those a straight decode
of the file gives; [3] onto a point whose part before it is not whole: the re-centre as before; [4] a point moved: its
slot invalid at once, no copy at its old place nor at its new one until rebuilt, then a copy at the new one; [5] a point
moved between its pre-roll's decode and its publish: not published (the compare-and-swap of the slot's state), built
again for the new point; [6] a changed cue rebuilds only its own pre-roll (the other slots' states, starts and parts
before them untouched; one part from the point on and one before it decoded), a deleted hot cue's part before it freed
at the next idle step, the CUE point on a hot cue one slot; [7] the memory cues their part from the point on only; [8]
mdj_pcm_backspin_ready: 12 s decoded behind (11.99 s not), the 5 s margin at 192 kHz, the track's start, the active
loop's in-point; not with a re-centre pending or the playhead outside the window; since test player 6f's check (FINDINGS
Addendum 85 §11) [9] (its M2) a before part that cannot be kept, a stretch that decodes short or no memory for it: the
decoder idle, the point marked none kept with nothing held, the refusal counted once, a jump onto it a re-centre as
before, a deleted cue's part freed at the next idle step, the point moved built whole, a hot cue moved to the track's
very start: the part before its old point freed; [10] (its low 5) in every state between the writers' stores
(MDJ_PCM_BARRIER hooked): the copy at a far jump empties the window before it moves its base, the main loop writes a
slot's point before its state's new generation; since test player 6f2 (FINDINGS Addendum 86; DECISIONS Q217) [1] the
part from the CUE point and a hot cue on 1 s at 44.1 and 48 kHz since DECISIONS Q218 (44,100 and 48,000 frames; 2 s as
6f2 was first built), the pre-roll's above (Q144), [2] the copy's window to 1 s after the point, [6] the rebuild one 1 s
part and one before part, [7] the CUE point's part 1 s, the memory cues' 0.544 s; [11] built 1 s long at 44.1 kHz, the
memory cues 0.544 s, at 96 kHz 0.544 s (and the copy so); a memory cue named as a hot cue too: invalid at once, rebuilt
1 s long, and back: rebuilt 0.544 s long, its buffer the pre-roll's size again; a deleted hot cue's slot the pre-roll's
size at the next idle step; hot cues moved about 40 times: never more than nine 1 s buffers, once idle one for each
point that needs one; no memory for a 1 s buffer: the pre-roll's 0.544 s; since release A60's review (its lows L1 and
L2) [12] the main loop's cue changes with the decoder run after any one of its stores in mdj_pcm_set_cues
(MDJ_PCM_SET_HOOK: a preemption there): a hot cue made a memory cue and back while a second point is built, the decoder
run until idle after each store in turn, and 24 random changes of lists of one to four points over six, one step or
until idle after each store: once idle every slot as its point needs (the kind's part, the source's frames, the parts
before whole, a 1 s buffer each hot cue and no other; a point's kind stored after its slot's invalidation, a build in
between took the old size for good); [13] the window's word of the audio thread's SCHED_FIFO (rt) not 1, not asked yet
or refused: the CUE point's and the hot cues' parts 0.544 s, a memory cue made a hot cue keeps its buffer, hot cues
moved and deleted: no buffer of a cue slot freed; granted: 1 s, resized as before

### preroll.x32
(l.819 until release A63)

preroll_test as a 32-bit binary passes, its output the host's (test player 6f, FINDINGS Addendum 85)

### preroll.arm
(l.821 until release A63)

ARMv5 preroll_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's
(test player 6f, FINDINGS Addendum 85)

### framerec.host
(l.823 until release A63)

the per-frame record (test player 6f, FINDINGS Addendum 85; Sander's decisions of 2026-12-01, DECISIONS Q200's first
item, Q203; tests/framerec_test.c, src/dj/mdj_framerec.h, 4 checks; tools/mdj_framerec.py), on the host and under
ASan+UBSan, the same output: [1] a synthetic session (12 s of frames, two far jumps, three slow frames, the
once-a-second samples) written and read back, the header and every field of every record as put; [2] the ring keeping
the newest records, oldest first, the overwritten counted and flagged; [3] nothing mapped or written without the flag,
the file written once when it goes, the ring unmapped; [4] nothing written to a FIFO (with no reader, and with one), a
link, a folder or a character device (/dev/null) at the path; and tools/mdj_framerec.py's summary of [1]'s file (the
frames by rule and the window's underruns under each, test player 6f's check's low 3; each far jump's frames in its
first 2 s and 6 s, those over 50, 100 and 200 ms, the longest, what overlapped each slow frame, --seconds' counts)
exactly tests/testdata/framerec_expected.txt; since test player 6f2 (FINDINGS Addendum 86) the frames' silent stop
counts (under each rule, in a slow frame) and the samples' 1 ms reader's and audio thread's own counts, flagged
(--seconds: their switches and share of the CPU; a sample without them, as a file of 6f's, shows neither; the 1 ms
reader's thread started again at 10 s: named so, its counts from 0)

### framerec.x32
(l.824 until release A63)

framerec_test as a 32-bit binary passes, its output and its file the host's (test player 6f, FINDINGS Addendum 85)

### framerec.arm
(l.826 until release A63)

ARMv5 framerec_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output and its file
the host's (test player 6f, FINDINGS Addendum 85)

### jumpplan.sim
(l.828 until release A63)

the jump plan through the player (test player 6f, FINDINGS Addendum 85; DECISIONS Q199's first item, Q200's first item;
tests/testdata/sim_jumpplan.txt + tests/jumpplan_check.py, fillorder_check.py --make's 100 s synthetic WAV and backspin
trace, --unit 0x0d, MDJ_SIM_TRACE=1, MDJ_SIM_PERIOD=512, MDJ_SIM_FPS=30): the far hot cue at 9 s: its pre-roll copied
into the window from 4 s and 8 frames before the point (to 1 s after it since DECISIONS Q218, and at most the sim's five forward
steps of 1152 frames more: 2 s as 6f2 was first built), and no window underrun (nor silent stop, since 6f2) from then
on, the big backspin 1 s after it included; the VINYL lights steady at the start, blinking at the other LEDs' 250 ms
after the far jumps, steady again before the backspin; the per-frame record written once beside the shots, read by
tools/mdj_framerec.py: about 30 frames a second, none over 50 ms, the far jump found with its pre-roll copied, every
frame under rule U (src/dj/mdj_decprio.h), the decoder's steps and the renders counted, and since
test player 6f's check (its low 5) the checkpoints in every deck frame in order and the stick's reads timed; from the
host, ASan+UBSan and 32-bit builds

### jumpplan.sim_arm
(l.830 until release A63)

the jump plan through the player as compiled for the unit (test player 6f, FINDINGS Addendum 85; the image's player
under qemu-arm): jumpplan_check.py passes on its sim_jumpplan.txt

### source.jump_plan
(l.832 until release A63)

the threads' part of the jump plan (test player 6f, FINDINGS Addendum 85; a check of the player's source, which only the
unit's threads run): the decoder thread gives its priority's rule the window's near margin before its loop; the record's
flag is /tmp/mdj_framerec; the record's flag for the other threads is set in one function only; the audio thread counts its renders with plain loads and stores of its own words (the one atomic builtin
in its body is the mark at its start: no exchange, compare-and-swap or other read-modify-write there; the main loop
takes the longest render by exchange). What the main loop does of it, its looks at the flag, a frame's record and
the jog's display, is `pass.$k`'s

### jumpplan.part2
(l.833 until release A63)

the jump plan's second part through the player (test player 6f's check, its lows 4 and 5, FINDINGS Addendum 85 §11;
tests/testdata/sim_jumpplan2.txt + tests/jumpplan_check.py --part2, fillorder_check.py --make's 100 s synthetic WAV,
MDJ_SIM_TRACE=1, MDJ_SIM_PERIOD=512, MDJ_SIM_FPS=30), once on the LED ring (--unit 0x0d) and once on the HT1621 glass
(--unit 0x05, --glass): the ring's two VINYL lights blink after a far jump in VINYL mode, go off with CDJ mode and stay
off through a far jump there until VINYL again; the glass's VINYL icon follows the mode only (lit from the start, never
off in VINYL mode, off in CDJ mode); the two recorders one at a time (the per-frame record's flag waits while the jog
recorder records, said once, and its recording starts at the look that writes the jog recorder's file; the reverse);
since DECISIONS Q211 (FINDINGS Addendum 85 §12) no recording above 48 kHz, since Q220 (FINDINGS Addendum 86 §13) none
above 44.1 kHz, on the 44.1, 48, 96 and 192 kHz WAVs jumpplan_check.py --make writes beside it (the sim's TRACK event
loads each): a recording under way stops at the look after a 96 kHz track loads, its file written whole
(tools/mdj_jogrec.py and mdj_framerec.py read back the records and bytes its stop line gives), a flag waits, each pause
said once (a 192 kHz load while paused says nothing), a flag gone while paused writes nothing, and recording starts at
the first look with a 44.1 kHz track (48 kHz until Q220) or none loaded; since test player 6f2 (FINDINGS Addendum 86) an
88.2 kHz track stops a recording under way too (6f's second check, its low 2: the pause above 48 kHz, not from 96 kHz);
since Q220 a 48 kHz track too (the jog recorder, started again at a 44.1 kHz track, stops, its file read back whole, the
pause said once, the line naming Q220; the per-frame record's flag with it waits, said once), the LOADING screen shown
before each TRACK load (DECISIONS Q216; its last frame written as loading.ppm beside the shots: the word in the middle
of a dark screen, nothing else), and each unit type's run in a folder of its own (6f's second check, its low 4: no file
of the one run read for the other's); from the host, ASan+UBSan and 32-bit builds

### jumpplan.part2_arm
(l.835 until release A63)

the jump plan's second part through the player as compiled for the unit (test player 6f's check, its lows 4 and 5,
FINDINGS Addendum 85 §11; the image's player under qemu-arm): jumpplan_check.py --part2 passes on its sim_jumpplan2.txt
on the LED ring (0x0d) and, with --glass, on the HT1621 glass (0x05); since DECISIONS Q211 (Addendum 85 §12) with no
recording above 48 kHz, on jumpplan_check.py --make's 48, 96 and 192 kHz WAVs (and 88.2 kHz since test player 6f2, with
the LOADING screen, each unit type in a folder of its own; since DECISIONS Q220, Addendum 86 §13, none above 44.1 kHz: a
44.1 kHz WAV records, a 48 kHz one pauses)

### source.jump_plan_fixes
(l.837 until release A63)

the decoder's thread after the fixes of test player 6f (FINDINGS Addendum 85 §11; a check of the player's source, which
only the unit's threads run — the sim pumps the decoder itself, so it kicks no thread; decprio_test [4] runs the kick on
the struct, farjump_test [5] on the model of the unit's CPU, and `pass.$k` the main loop's use of it): mdj_decprio_kick
is called at one place, for it is the main loop's alone (M1); the main loop sets the decoder thread's id 0 once it has
joined that thread, so no kick reaches an id another thread may take

### source.thread_counts
(l.838 until release A63)

the 1 ms reader's and the audio thread's own counts for the per-frame record (test player 6f2, FINDINGS Addendum 86; the
jump study's ask, work/jump_screen/REPORT.md, outside the tree: what took the CPU in the freezes during big backspins; a
check of the player's source, which only the unit's device path runs — the sim starts neither thread;
tests/framerec_test.c and the reader's summary carry the record's fields): app_fr_ru, the once-a-second
getrusage(RUSAGE_THREAD) into a thread's own three words, is held whole: plain stores only, nothing that waits, prints
or allocates; the audio thread calls it once, inside its per-frame record's block after it has let the deck lock go, at
most once a second; the reader's tick calls it only while a recording runs, at most once a second, and mdj_rd_loop calls
the tick once, right after it lets the deck lock go; the decoder's and the main loop's own samples go through it too
(five mentions: its definition and four calls); the once-a-second sample (app_fr_second) puts the reader's and the audio
thread's six words at the record's bytes 36-59 and flags them, bit 0 the reader running, bit 1 the audio thread

### source.plays_backwards
(l.839 until release A63)

the deck's transport playing backwards for the decoder's priority (test player 6f2's check, its M1, FINDINGS Addendum 86
§14; DECISIONS Q221; a check of the player's source, which only the unit's device path acts on — the sim pumps the
decoder itself, so no decoder thread reads it there; decprio_test [5] runs the rule and the switching on the struct,
farjump_test [6] the deck's predicate and reverse play on the model of the unit's CPU): the decoder's word is written in
one place, by the main loop once a pass (`pass.$k` sees it change with the deck's direction); mdj_decprio_update hands
the rule that word, read atomically; mdj_deck_back counts the platter out first (mdj_deck_held: a backspin, touched or
coasting, never counts as the transport; it is held whole)

## the pin check on the public copy (release A60, FINDINGS Addendum 87)

### release.pins_test
(l.843 until release A63)

release/check_pins.py works on the public copy and keeps every check on the full tree (release A60, FINDINGS Addendum 87
§3; DECISIONS Q223: the pin check's change for the public copy; release/check_pins_test.py): 36 cases on synthetic
trees, counted as they run, each the script run as a program with its exit code and a phrase of its output wanted — the
full tree consistent, and refused when it lacks AGENTS.md, HANDOVER.md, STATUS.md, all three or the guide, also lacking
only some of what the public copy leaves out (docs/DECISIONS.md or maint/ still there) or all of it without a
THIRD-PARTY.md at its top (a main tree that lost its private files is not taken for the copy), or a public copy with
HANDOVER.md or STATUS.md put back, and the checks of AGENTS.md, HANDOVER.md, STATUS.md and docs/DEVELOPING.md still made
there; the public copy (STATUS.md, HANDOVER.md, docs/DECISIONS.md and maint/ left out, the agent files by default, a
THIRD-PARTY.md at its top) consistent without the agent files and with AGENTS.md kept (then read, a fault in it found),
refused without the guide, and every other document's checks still made on it (a stale README pin, SAFETY's and
BRINGUP's quotes, verify.sh's PASS text and V3_SHA line, two CLEARED rows, a CLEARED row with another hash, a row NOT
CLEARED, no STOCK row, a WITHDRAWN hash in upper case without an ellipsis), the guide read as AGENTS.md is. Stand-in
hashes only, so it passes in the full tree and in the public copy alike. Not pinned here: the real documents
(finish_release.sh runs check_pins.py on them) and the public copy as the export makes it (the export is not in the
tree). Until release A65 the two hashes stood in HANDOVER.md, and it had 27 cases

## the CDJ's audible pause (test player 6g, FINDINGS Addendum 90)

### pause.host
(l.848 until release A63)

the CDJ's audible pause in the deck (test player 6g, FINDINGS Addendum 90 §1; DECISIONS Q226, Q241, Q243-Q245, W59: the
CDJ-2000NXS2's own rule, measured in its emulator and read in its code, work/cdj_pause/REPORT.md and CODE_CHECK.md
outside the tree; tests/pause_test.c, src/dj/mdj_deck.h's mdj_stut_*, 59 checks since its fix round, FINDINGS Addendum 90
§11, DECISIONS Q248, Q249, work/cdj_pause/MORE.md and MANUAL.md outside the tree; 46 before), on the host and under
ASan+UBSan with leak checks, the same output: [1] PAUSE in CDJ mode at P: exactly 908 frames of zero, then the track's
[P - 7644, P) bit for bit, 20 passes back to back (hard seams, unity gain), the clock, the heard and the shown position
at P; [2] PLAY while looping: 12 frames of zero, then the track from P; [3] CUE in pause while looping, held 2 s: the
last value held and faded over 15 frames by 1 - (3t^2 - 2t^3), t = k/16, to the integer, then silent on the cue point at
P, no preview (Q248), nothing at its release; a SEARCH tap there: the loop at once, P unchanged (Q249; it moved P a half
frame before); CUE while looping with P on the cue: the same; CUE held on the cue point: the preview from it at once,
bit for bit; its release: the preview's last frame faded, silence; PLAY during the hold plays on; [4] a back cue: the
fade, then silence (no loop); a load silent; VINYL mode's back cue a hard cut as before; [5] SEARCH while looping:
forward the running pass plays on to the new P, back past the read head it ends at once, the next pass from the new P
less the slice; held, the 4x scan, the stutter at its end; [6] the jog in CDJ mode: P in whole half-frame steps at the
frame search's scale (384 counts: 27 steps), under a step nothing, the remainder kept; on a cue point (a load, CUE in
pause, a back cue, a CUE preview's end) seven turns, a nudge to three turns, slow and fast, both ways, the top touched:
every frame zero, neither P nor the cue moved (Q249, MORE.md §1; before, a turn of a step started the loop); a SEARCH
tap there, then the jog moves P as in pause; REV the other way; [7] VINYL on while looping: zero at once; off while
paused: 1300 frames of zero (29.5 ms: the CDJ's blip as silence, MORE.md §4; 908 before), then the loop from its start;
VINYL mode silent in pause and its frame search heard as before; a SEARCH tap on a VINYL deck standing on its cue point
steps it and pauses it the CDJ's way: VINYL off, the zero, then the loop at the step's P; [8] the slice's part before
the track's start silent (Q244); [9] a 48 kHz track: 8320 source frames (13/75 s) every 7644 output frames; [10] +8.9 %
and -8.9 %: a pass every 7644 / s output frames (7019.25, 8390.82, within 0.6), each from P less the slice, the fader
moved while paused taking effect; [11] MASTER TEMPO at +8.9 %: the cut where the listener is, every frame from the
slice, a pass every 7019 frames within 3 % (not sample-exact, as the CDJ's), the source read at 1.0 inside the
stretcher's segments (the pitch kept), the heard and shown position P, PLAY from P at once; [12] the track's end silent,
a beat jump while looping starts the next pass at once, a hot cue plays at once, REV keeps the slice forwards; [13] the
decoded window (src/dj/mdj_pcm.h on WAVs it writes) at 44.1, 48, 96 and 192 kHz: [P - 13/75 s, P) kept behind the paused
playhead through 3 s of stutter with the window's oldest frames given up, nothing missed, the output bit for bit the
same deck's on the whole track in RAM; a far jump and a pause at once: the slice not decoded yet zero, no underrun, no
seek asked, then whole; [14] (its fix round, MORE.md §2) a fast jog forward while looping, a turn in 0.2 s and five in 1
s (9x): P where the counts put it, every frame a copy of the track's read forwards at normal speed, no seam but a jump
of 40 blocks (294 frames each) at a block's start 60 or more behind P, and new passes from P less the slice; no block
begun 60 or more behind P without a jump; the jog stopped, it plays on to P within 60 blocks and loops; a slow one
(0.45x) and a fast one back never jump, each pass from the moving P less the slice; a 48 kHz track's blocks 320 source
frames, its jumps 12,800

### pause.x32
(l.849 until release A63)

pause_test as a 32-bit binary passes, its output the host's (test player 6g, FINDINGS Addendum 90 §1)

### pause.arm
(l.851 until release A63)

ARMv5 pause_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's (test
player 6g, FINDINGS Addendum 90 §1)

### pause.sim
(l.853 until release A63)

the CDJ's audible pause through the player (test player 6g, FINDINGS Addendum 90 §1; tests/testdata/sim_pause.txt +
tests/pause_check.py, its ramp tracks at 44.1 and 48 kHz, --unit 0x0d, MDJ_SIM_TRACE=1), from the host, ASan+UBSan and
32-bit builds, their audio the same: at 44.1 kHz its 17 checks against the CDJ's numbers (12 before its fix round,
FINDINGS Addendum 90 §11) (PAUSE: 908 frames of zero, then [P - 7644, P) bit for bit, ten passes and more, hard seams;
PLAY while looping: 12 frames of zero, then P; PAUSE again; CUE in pause, held 200 ms: the last frame out faded over 15
frames by 1 - smoothstep, then silence while held, the cue at P, no preview (Q248); its release: nothing, silence on the
cue point; SEARCH tapped there: the loop at once, P unchanged (Q249; P + 294 before); the jog's 384 counts: P + 27
steps, the running pass on to it, then the new slice; VINYL: zero; CDJ mode again: 1300 frames of zero (908 before),
then the loop; +9 % while paused: a pass every 7644 / 1.09 frames within 0.6, each from P less the slice; PLAY: 12
frames of zero, then P; a back cue: faded, silence on the cue point; there a JOG and a PUSH of a turn in 0.2 s through
the 1 ms reader ignored, silent, P unchanged; CUE held there: the preview from it at once; its release: faded, silence;
a SEARCH tap there: the loop at once, P unchanged; a PUSH of a turn in 0.2 s while looping: P 270 steps on, no seam but
+1, a jump of 40 blocks or a new pass from P less the slice, at least 3 jumps, the final P reached within 60 blocks
after the push, then whole passes), at 48 kHz its 3 (908 frames of zero, then a pass every 7644 output frames, 8320 of
the track's, every frame from [P - 8320, P]; PLAY: 12 frames of zero, then P); since its second fix round (its fresh
check's L1, DECISIONS Q244, FINDINGS Addendum 90 §12) the state a load leaves by AUTO CUE: on (the settings' default;
tests/testdata/sim_pause_load.txt), the deck on the cue AUTO CUE placed, a JOG ignored, a SEARCH tap leaving P (2
checks); off (--settings auto_cue=0, a fresh file each run: the sim writes it back), since test player 6h (DECISIONS
Q253, FINDINGS Addendum 91 §3; tests/testdata/sim_pause_loadoff.txt; before, sim_pause_load.txt's 4 checks) as the CDJ:
the load onto the empty deck playing at once from the track's start, its line; PAUSE; the ramp loaded again onto the
paused deck: paused where the load left it, silent up to the JOG (6g's fresh look's L-c); the JOG moving P 27 half-frame
steps and the loop following, a SEARCH tap a step, CUE setting the cue at P with the fade and silence, no preview, its
release nothing; the ramp loaded onto the deck standing on that cue: playing at once from the track's start, its line (8
checks); every output bit-identical across the three builds

### pause.sim_arm
(l.855 until release A63)

the CDJ's audible pause through the player as compiled for the unit (test player 6g, FINDINGS Addendum 90 §1; the
image's player under qemu-arm): pause_check.py passes on sim_pause.txt at 44.1 kHz (17 checks since its fix round, 12
before) and 48 kHz (3), the audio the host build's frame for frame; since its second fix round (FINDINGS Addendum 90
§12) sim_pause_load.txt with AUTO CUE on (2 checks) and, since test player 6h (DECISIONS Q253, FINDINGS Addendum 91 §3),
sim_pause_loadoff.txt with it off (8 checks; before, sim_pause_load.txt's 4), each the host build's frame for frame

### transport.play_on_loop
(l.857 until release A63)

PLAY with SYNC onto a loop the deck stands on (test player 6g, FINDINGS Addendum 90 §4; DECISIONS Q199's fourth item;
test player 4's check, its low 2; tests/transport_test.c [8], 8 checks, the host's run above; the ASan+UBSan, 32-bit and
ARMv5 runs pass it whole): RELOOP on a paused deck, PLAY, PLAY in phase 0.3 beat before the in-point: played on frame
for frame into the loop and round it, in phase (the render pulled it onto the in-point, 6202 frames, out of phase by the
move); a memory loop's CALL the same (0.4 beat before); moved into the loop: inside as before, nothing waits; 1.5 beats
before (no phase move goes so far): the render's rule as before; the wait armed by the in-phase seek

### deck.rev_heard
(l.858 until release A63)

REV with keylock: the heard position (test player 6g, FINDINGS Addendum 90 §5; DECISIONS Q200's second item; test player
5.1's check, its low 5: up to 175 ms off; tests/deck_test.c [24], 7 checks since its fix round, 6 before, the host's run
above; the ASan+UBSan, 32-bit and ARMv5 runs pass it whole): 2 ms clicks played backwards with MASTER TEMPO at +6 %
(44.1 and 96 kHz) and with KEY SHIFT +3 at +6 %, each heard where mdj_deck_heard_pos (BEAT SYNC's, the output clock's,
Pro DJ Link's) said the deck was within 3 ms of the same deck played forwards, worst 25 ms; since its fix round (its
independent check's L5: the fold had no test) a 1 s loop played backwards with MASTER TEMPO at +6 %: the heard position
inside the loop at every 64-frame period, folded where the clock has wrapped to the out-point before the ear, a click 3
ms after the in-point heard on each pass within 25 ms of where it said

### reader.reads_first
(l.859 until release A63)

the 1 ms reader reads first, and the nudge goes on through a key's wait (test player 6g, FINDINGS Addendum 90 §3, §7;
DECISIONS Q200's fourth item, 6a's check, its follow-up's low 3; Q199's third item, 6b's check, its low 1;
tests/reader_test.c [11] and [14], the host's, 32-bit and ARMv5 runs above): held 60 ms right after a step, the lock
finds the reader with the record of its next period read and kept, none skipped (Q157's probe first read nothing then),
in the reader's first period of the hold as its own clock readings count them (in every build: a count, not a timed
gap); waits of 70, 93 and 35 ms during a push at 180 degrees a second leave the deck's nudge the same as without the
wait at every read of the 100 ms after it, never 0 (the summed feed's 0 there printed beside it)

### beat0.sim
(l.860 until release A63)

the phantom first beat (test player 6g, FINDINGS Addendum 90 §6; DECISIONS Q200's third item; Addendum 75 §17;
tests/testdata/sim_beat0.txt + tests/beat0_check.py, the synthetic track with its grid 200 ms later, MDJ_SIM_TRACE=1),
from the host, ASan+UBSan and 32-bit builds: played from frame 1, jumped back to the start while playing, and a 1-beat
loop from frame 1: no beat numbered 0 or below sent (frame 0 is no beat there), the first beat after the PLAY and the
jump beat 1 at frame 8820, the loop's four and more each beat 1; since its fix round (its independent check's L5: the
other walk, app_pl_after, had no test) a JITTER of 6.5 ms on the last pass before the loop's first beat: both walks find
the beat after it as the loop's first again (frame 8820, not frame 0), so the pending beat is judged and dropped as
superseded, not sent (5 checks; 4 before)

### beat0.sim_arm
(l.862 until release A63)

the phantom first beat through the player as compiled for the unit (test player 6g, FINDINGS Addendum 90 §6; the image's
player under qemu-arm): beat0_check.py passes on sim_beat0.txt (5 checks since its fix round, 4 before)

### lockalloc.lines
(l.864 until release A63)

the main loop's lines with the deck lock held (test player 6g, FINDINGS Addendum 90 §2; DECISIONS Q199's second item;
release A59's second check, its low, Addendum 82 §23; tests/lockalloc_test.c [7] and its print hooks, the runs above):
MASTER TEMPO on, the hot cue bank flipped, TEMPO RANGE's toast and MASTER TEMPO off, acted on with the lock held, their
lines out in order, none printed with the lock held, none written from the shared buffer after it (a copy made under the
lock); no stdio print with it held in [1]-[6] nor in the synthetic sessions, in the host, ASan+UBSan, 32-bit and ARMv5
builds ([7]'s three checks counted up to [8], test player 6i's, which follows it)

### lockalloc.pause
(l.865 until release A63)

nothing allocated, freed or printed under the deck lock while the CDJ's pause loops (test player 6g, FINDINGS Addendum
90 §1, §2; SAFETY D5; tests/lockalloc_test.c --sim on sim_pause.txt, the 44.1 kHz ramp pause_check.py made above, --unit
0x0d): the session's PAUSEs, PLAYs, CUE, SEARCH, jog, VINYL and tempo steps (since its fix round also CUE held on the
cue point and the 1 ms reader's PUSHes on the cue point and while looping, as the sim feeds them) rendered with the
allocator and the prints counted per thread, the host's and the 32-bit build's lockalloc_test above: no allocator call
and no stdio print with the lock held

### cost.pause

the audible pause's cost on the ARM926 (test player 6g, FINDINGS Addendum 90 §1; cpu_bench keylock_deck 7,
bench/periodmax.c, 256-frame periods, qemu-arm's exact counts): paused in CDJ mode at +6 % $S7S ARM instructions a
second (playing there $S0S: at most 5 % more) and with MASTER TEMPO $M7S (playing $M0S: at most 5 % more), its largest
period $s7l and $m7l (<= 0.2 M and 0.5 M); the stutter costs what playback costs (VINYL's silent pause: event 3's)

When it fails: the audible pause's cost on the ARM926: paused in CDJ mode at +6 % $S7S a second against $S0S playing (at
most 5 % more), with MASTER TEMPO $M7S against $M0S, largest $s7l (<= 0.2 M) and $m7l (<= 0.5 M)

When it fails: the audible pause's cost on the ARM926: cpu_bench keylock_deck gave no count (periods $s0n $s7n $m0n
$m7n: wanted 172 each)

### aulog.tsan
(l.885 until release A63)

aulog_test whole under ThreadSanitizer (test player 6g's second fix round, its fresh check's L5, FINDINGS Addendum 90
§12): [1]-[5], its 24 checks (23 until test player 6h, whose main loop pass also runs its readers of the words the audio
thread writes, app_out_lead and app_audio_step: FINDINGS Addendum 91 §4, 6g's fresh look's L-b: each of au_xrun_seq,
au_periods_now and au_lat_frames plain again gives a report), the player's audio thread on the stand-in PCM against the
main loop's own functions, the crash child and the refused SCHED_FIFO, race-free with NO suppression (run with the
address space's randomisation off where the host's kernel needs it for TSan: setarch -R); 6g as built gave 27 reports
here (24 in the deck lock's holder record, Addendum 90 §11 item 11), the fix round's first form 3 (the test's own setup,
and the player's au_periods_want, a plain word the main loop and the audio thread share: relaxed atomics since)

## CUE/LOOP CALL, the loop's dip (test player 6h, FINDINGS Addendum 91)

### calldip.host
(l.890 until release A63)

CUE/LOOP CALL and the loop-repeat dip in the deck (test player 6h, FINDINGS Addendum 91 §1, §2; DECISIONS Q251, Q252,
W59: the CDJ-2000NXS2's own program as measured in its emulator, work/cdj_pause/CALL.md and LOOP.md outside the tree;
tests/calldip_test.c, src/dj/mdj_deck.h's mdj_mem_call and mdj_dip_*, 110 checks; 6h's check's L2, L3, L5, L8: 9 more;
DECISIONS Q257: 7 more; release A61, FINDINGS Addendum 92, 6h's fresh look's L-B and L-D and a fault found with them: 7
more; A61's independent review, its L1, L2 and N1: 7 more; its fresh check, its M1, L1 and L2: 4 more; its second check,
its M-a, L-a and L-b: 6 more, [27] rewritten; its third check, its L-1 to L-4 and the SLIP PAUSE exception: 14 more,
[27] and [30] rewritten, [26] read before a render; release A62, FINDINGS Addendum 94, A61's final check, its L-1 to
L-3: 10 more, [33] extended; release A65, FINDINGS Addendum 107, DECISIONS Q309: 6 more, [19], [21] and [22] rewritten;
its one stop, FINDINGS Addendum 108: 4 more, [33] rewritten, [27], [30], [31] and [34] with the player's own stop in
place of a bare one), on the host and under ASan+UBSan with leak checks, the same output: [1] CALL back while playing in
CDJ mode: the sound cut hard (exact zero from the next frame), standing silent on the called point, now the cue point;
PLAY: the track from it at once; a back cue returns there; [2] the stutter cut hard the same way; [3] standing on a cue:
silent, one point a press, a stored loop's in-point armed among them, nothing past the ends; [4] on a called point the
jog ignored, a SEARCH tap starts the stutter with P unchanged, CUE previews and its release fades back; [5] a stored
loop: standing on its in-point, armed; PLAY loops at once with no fade-in; a back cue keeps it armed; CUE held previews
it looping; [6] during loop playback CALL back halves and forward doubles the loop; in a preview or paused it calls; [7]
VINYL mode with its brake and start set: a hard cut, PLAY from the called point at once, PLAY after a plain pause still
ramping; a loop playing, PAUSE's brake under way: CALL calls (no halving); [8] hot cues unchanged, MASTER TEMPO cut
hard; [9] a loop of 46,054 frames: its last 44 frames by S(j/44), the last an exact zero, the next pass's first 43 by
S((i+1)/44), every pass out - in long, the 43 gains within 3e-5 of LOOP.md's measured table; [10] 4,096 frames and
longer dip, every shorter loop joins hard, one of the CDJ's 26 measured lengths missed (its hand-set 3,846); [11] +8.9 %
and -8.9 %: every output frame the level times S at its source position, 88 / s frames a dip, a pass every 46054 / s
frames; [12] a 48 kHz track 48 frames a side; VINYL as CDJ mode; [13] MASTER TEMPO at 0 and +8.9 %: one dip a pass
through the stretcher; [14] the first repeat after LOOP OUT past the end: the last frame held and faded over 43 frames,
2 zeros, the loop from in + 33 faded in; QUANTIZE's end behind the playhead: in + its part of the beat + 33; [15] a
halving behind the playhead: 18 frames on by S(j/44) from j = 43 (the CDJ's pre-fade), the last of them held and faded
over 87, 10 zeros, in + 69; the new end 43 frames ahead the same jump, 44 ahead none (the regular fade-out's whole
curve); far ahead, doubling, a loop not made shorter: no jump; CALL back during loop playback the same halving; [16] no
dip at LOOP IN, EXIT, PLAY from the in-point, RELOOP from outside, REV, the stutter (hard seams), a hot cue in a
fade-in; [17] SLIP's return from a loop: held and faded over 43, 2 zeros, the track where it would have been, faded in;
[18] a relocation (a hot cue) in a halving's pre-fade, its hold, its zeros or the fade-in after it: the track from the
cue at once and on through the old landing (no stale fade-in); a hot loop right after LOOP OUT past the end: the regular
repeat, no jump; [19] with QUANTIZE on and a beat grid a 4-beat AUTO LOOP halved behind the playhead, at its beats 3.26
and 2.26, and a loop of one beat at 0.76, by LOOP 1/2X, a smaller BEAT LOOP size and CALL back: the beat that runs is
played out, the loop of one beat to its end, then the loop repeats from its start (release A65, DECISIONS Q309;
jumpwait.$k has the rest); the end 43 frames ahead: the jump (the same sound) lands in phase (DECISIONS Q257), where the
wrap before 6h had the track when the fade-in begins; +6 % (the clock exactly there, the fade-in's first frame rendered
before it is read since A61: 6h's fresh look's L-A); QUANTIZE off with the grid, and no grid: in + 69, the CDJ's
measured; [20] (A61, L-B) a halving pressed while the old loop's own end dip runs: the pre-fade multiplied into it
(LOOP.md: "multiplied into a fade already running"), zero from the old loop's last frame on, 10 and 30 frames before the
old end frame for frame, and on the level track the output never rising from before the key to the fade-in (1 to 50
frames before the old end at tempo 0, 10 and 30 at +6 %); [21] a loop made many times shorter (45,000 frames set to 1/4
beat): the pass to its old end, then whole passes, the loop on (release A65; A61's L-D, the jump in phase wrapped by the
remainder, until then); QUANTIZE off: in + 69; [22] a loop too short to dip, halved (3,000 frames, and 300, next to the
shortest there is since release A64): to its old end, then hard joins, every pass bit for bit, and a fade-in still
running at its end, set by hand, ends at the wrap (A61); [23] (A61's review, L1) PAUSE right after a halving in CDJ
mode: the jump not finished dropped, PLAY: 12 zeros, then the track from P taken into the loop, bit for bit; with MASTER
TEMPO at six playheads no dip after PLAY; a jump's fade-in still to end at the PAUSE (set by hand since release A65), P
moved back before its landing: dropped, the track bit for bit through the old landing; [24] (L2) VINYL with its start
ramp: PAUSE during the start turns it into the brake and pauses the CDJ's way: VINYL off there gives 1300 zeros, then
the stutter, and CUE there sets the cue and stands silent (Q248); [25] (N1) LOOP OUT on a paused deck with its end at P,
then P moved back into the loop by SEARCH: the first repeat after PLAY the regular one; moved on past the end: LOOP
OUT's jump as without the taps; [26] (the fresh check's M1, in A60 too) a back cue during VINYL's start or its brake
ends the ramp, at once (before a render: the third check's round): the next PLAY starts at once; [27] (its L1; its
second check's L-a and L-b; its third check's L-1 and L-3) a stopped deck keeps no VINYL start or brake: the track's end
ends it in its render, during a 2 s start and during a 1 s brake (PLAY there starts the deck, its flag cleared as the
main loop clears it; after a search back to 10 s PLAY plays there); PLAY at the end leaves none (the deck still: LOAD
LOCK free); the stick gone during a start or a brake (mdj_deck_stop): it ends with the deck at once, and PLAY before the
next render, or some renders later, starts the deck from a stand; [28] (its L2; rewritten in release A65) a CUE preview
ends a SLIP PAUSE, as on a CDJ, and PLAY plays from the CUE point; PAUSE in that start: a SEARCH tap in CDJ mode moves
P; [29] (its second check's M-a, in A60 too) a let-go during a CUE preview starts VINYL's start, the preview's end ends
it, PLAY starts at once (also with MASTER TEMPO); [30] (L-a; the third check's L-2, L-3, L-4) a backspin's coast at a
back cue or CALL ends with the deck: a read of the jog before the next render starts nothing, PLAY plays (from the
called point bit for bit); the stick gone ends one too (also SLIP's scratch, with no return to the shadow); CALL during
VINYL's start: PLAY from the called point bit for bit, with no VINYL start; [31] (the third check's L-3: its P5, P6) the
stick gone during VINYL's brake: a hot cue plays on at full speed after it, CUE previews at full speed and PLAY after
its release plays; [32] (L-4) a back cue, CALL or the preview's end during a coast, PLAY before the next render: PLAY
plays; [33] SLIP PAUSE's brake ends with the deck (the stick gone in it): PLAY spins up from a stand, and a hot cue and
CUE's preview play at full speed (A61's final check's L-1: up to release A64 the brake stayed, and slowed them down); a
hot cue pressed and let go in it ends the brake and the pause, and the track plays on where it would have been (release
A65, as on a CDJ), also when a hand had the cue meanwhile; a slip hot cue held into the track's end gives way to the
track there, out of a start at the tempo at once, and with PAUSE under the button it is silent there, until PLAY brings
the track back; [34] (A62: its L-3) a stop that is no key handler during a coast (the stick gone, the track's end in a
render): the coast ends with the deck, and PLAY before the next render plays (it was taken as PAUSE); a hot cue or CUE
there plays at full speed from its point (it followed the stale coast); on a playing deck the coast is left alone (a hot
cue keeps it, PLAY pauses), and in SLIP, a hot cue's button let go or its loop left during one, the platter has the
track, and PLAY makes a slip pause of it; [35] SLIP off in SLIP PAUSE after PAUSE under a hot cue's button that is let
go while STOP TIME brakes: an ordinary pause, nothing of the brake is left, and the next hot cue plays on at full speed,
MASTER TEMPO off and on

### calldip.x32
(l.891 until release A63)

calldip_test as a 32-bit binary passes, its output the host's (test player 6h, FINDINGS Addendum 91 §1, §2)

### calldip.arm
(l.893 until release A63)

ARMv5 calldip_test passes as compiled for the unit (a static ARM EABI binary under qemu-arm), its output the host's
(test player 6h, FINDINGS Addendum 91 §1, §2)

### calldip.sim
(l.895 until release A63)

CUE/LOOP CALL and the loop-repeat dip through the player (test player 6h, FINDINGS Addendum 91 §1, §2;
tests/testdata/sim_calldip.txt + tests/calldip_check.py on pause_check.py's 44.1 kHz ramp, --unit 0x0d,
MDJ_SIM_TRACE=1), from the host, ASan+UBSan and 32-bit builds, their audio the same: its 10 checks: LOOP IN and OUT
through the MDJ-900's panel, the playhead at the end: the first repeat the CDJ's jump (the last frame out held and faded
over 43 frames, 2 zero frames, the loop from in + 33 faded in), then whole passes each with the dip (its last 44 frames
by S(j/44), the last an exact zero, the next one's first 43 by S((i+1)/44)); MEM stores the loop and a cue; CALL back
while playing: exact zero from its block on, standing on the memory cue, the cue point there; PLAY: the track from it at
once; CALL back standing on it: the stored loop's in-point, silent, armed, the cue point moved; PLAY: the loop at once
from its in-point, the dip at each repeat; a back cue keeps it armed; PLAY loops again; CALL back during loop playback
past its half: LOOP 1/2X with the jump (18 frames on by S(j/44) from j = 43, the last of them held and faded over 87, 10
zeros, in + 69: QUANTIZE off in this session, DECISIONS Q257); CALL forward: 2X, no jump

### calldip.sim_arm
(l.897 until release A63)

CUE/LOOP CALL and the loop-repeat dip through the player as compiled for the unit (test player 6h, FINDINGS Addendum 91
§1, §2; the image's player under qemu-arm): calldip_check.py's 10 checks on sim_calldip.txt, the audio the host build's
frame for frame

### lockalloc.calls
(l.899 until release A63)

nothing allocated, freed or printed under the deck lock while CUE/LOOP CALL, the loop's dip and the loads without AUTO
CUE run (test player 6h, FINDINGS Addendum 91; SAFETY D5; tests/lockalloc_test.c --sim on sim_calldip.txt and, with
auto_cue=0, sim_pause_loadoff.txt, on pause_check.py's ramp, --unit 0x0d): the CALLs, the loop's jumps and repeats, the
halving and the doubling, the loads onto an empty deck, a paused one and one standing on a cue rendered with the
allocator and the prints counted per thread, the host's and the 32-bit build's lockalloc_test: no allocator call and no
stdio print with the lock held

### cost.loop_dip

the loop-repeat dip's cost on the ARM926 (test player 6h, FINDINGS Addendum 91 §2; cpu_bench keylock_deck 8 and 9,
bench/periodmax.c, 256-frame periods, qemu-arm's exact counts): a 0.1 s loop repeating with the dip at +6 % $p8m ARM
instructions a period on average (its hard join, the 4,000-frame loop: $p9m; at least 300 more (the measure sees the
dip: 6h's check, L7), at most 2 % more), with MASTER TEMPO $t8m ($t9m), the largest period $p8l and $t8l ($p9l and $t9l:
at most 20,000 more)

When it fails: the loop-repeat dip's cost on the ARM926: at +6 % $p8m a period against the hard join's $p9m (at least
300 more, at most 2 % more), with MASTER TEMPO $t8m against $t9m (at most 2 % more), largest $p8l and $t8l against $p9l
and $t9l (at most 20,000 more)

When it fails: the loop-repeat dip's cost on the ARM926: cpu_bench keylock_deck gave no count (periods $p8n $p9n $t8n
$t9n: wanted 172 each)

### gate.no_sanitizer_options
(l.914 until release A63)

no sanitizer option of the caller's reaches a leg (test player 6h; 6g's fresh look, work/tp6g/patches/CHECK3_6G.md's
L-c: an inherited TSAN_OPTIONS=report_bugs=0 let a racing build pass the ThreadSanitizer legs, an ASAN_OPTIONS
exitcode=0 or log_path, an LSAN_OPTIONS or UBSAN_OPTIONS suppressions file could do the same): verify.sh unsets
ASAN_OPTIONS, UBSAN_OPTIONS, TSAN_OPTIONS, LSAN_OPTIONS and MSAN_OPTIONS before its first leg, in its code (not a
comment: 6h's check, L6), each leg a subshell of the run (a leg that wants an option sets its own), and none is set in
this leg's subshell

### cost.halving

a halving's jump on the ARM926 (6h's check, its note: no division a hold frame; FINDINGS Addendum 91 §9; cpu_bench
keylock_deck 10 and 11, bench/periodmax.c, 256-frame periods, qemu-arm's exact counts): at tempo 0 the largest period
with the jump (its pre-fade, the hold and fade over 87 frames, 10 zeros, the fade-in) $q10l ARM instructions, the
control's (the same loops, no jump) $q11l: at least 2,000 more (the measure sees the jump), at most 20,000 more (a
software division a hold frame costs about 30,000)

When it fails: a halving's jump on the ARM926: at tempo 0 the largest period with the jump $q10l against the control's
$q11l (at least 2,000 more, at most 20,000 more)

When it fails: a halving's jump on the ARM926: cpu_bench keylock_deck gave no count (periods $q10n $q11n: wanted 172
each)

## a loop halved with QUANTIZE on (releases A61 and A65, FINDINGS Addenda 92 and 107)

### halving.sim
(l.934 until release A63)

a loop of one beat halved in its second half with QUANTIZE on and a beat grid, through the player (release A65, FINDINGS
Addendum 107 §6; DECISIONS Q309; until then, from release A61 on, the jump in phase of Q257;
tests/testdata/sim_halveq.txt + tests/calldip_check.py --halved on pause_check.py's 44.1 kHz ramp with the synthetic
ANLZ's 128 BPM grid, --unit 0x0d, MDJ_SIM_TRACE=1), from the host, ASan+UBSan and 32-bit builds, their audio the same:
its 3 checks: LOOP IN and OUT through the MDJ-900's panel with QUANTIZE on, a one-beat loop on the grid (within 1 % of
128 BPM's beat), its end ahead of the playhead: the track bit for bit to the end's dip, then whole passes with the dip;
CALL back during loop playback past its half: LOOP 1/2X, and the pass that runs plays on to the end of its beat, as if
nothing had been pressed; from there the shorter loop from its first frame, whole turns to the end of the session, each
with the regular repeat

### halving.sim_arm
(l.936 until release A63)

a loop halved with QUANTIZE on and a beat grid through the player as compiled for the unit (releases A61 and A65,
FINDINGS Addenda 92 and 107; the image's player under qemu-arm): calldip_check.py --halved's 3 checks on sim_halveq.txt,
the audio the host build's frame for frame

### cost.halving_in_phase

the in-phase landing of a halving's jump on the ARM926 (release A61, FINDINGS Addendum 92; DECISIONS Q257; 6h's fresh
look's L-D; cpu_bench keylock_deck 12, 10 and 11, bench/periodmax.c, 256-frame periods, qemu-arm's exact counts): at
tempo 0 the largest period with the jump landing in phase (QUANTIZE on, a 120 BPM grid, the new end 20 frames ahead of
the playhead: behind it the beat is played out since release A65; the bench: 2 halvings, both armed to land in phase) $r12l ARM instructions, against the control's $r11l (no jump: at least 2,000 and at most 20,000
more) and the same jump on in + 69's $r10l (QUANTIZE off; the bench: none in phase; at most 1,000 more: the remainder's
cost)

When it fails: the in-phase landing of a halving's jump on the ARM926: at tempo 0 the largest period with the jump in
phase $r12l against the control's $r11l (at least 2,000 and at most 20,000 more) and in + 69's $r10l (at most 1,000
more); the bench's count of in-phase jumps: event 12 $ph12, event 10 $ph10 (wanted 1 and 1: 2 of 2 and 0 of 2)

When it fails: the in-phase landing of a halving's jump on the ARM926: cpu_bench keylock_deck gave no count (periods
$r10n $r11n $r12n: wanted 172 each)

## the source buttons, the LINK source (test player 6i, FINDINGS Addendum 96)

### synth_stick.host
(l.959 until release A63)

the synthetic stick of test player 6i (tests/synth_stick.py, FINDINGS Addendum 96 §8): its export.pdb, DeviceSQL as
rekordbox writes it, read by the player's own parser (lib_test --dump): 12 tracks, 2 artists, 1 album, 2 keys, 4
playlists (a folder among them), 10 playlist entries, no artwork; every track's audio and its analysis where the
export's rows say

### source_buttons.sim
(l.960 until release A63)

the source buttons and the browser's levels on the MDJ-900 (test player 6i, FINDINGS Addendum 96 §1, §2, §5; DECISIONS
Q274, the CDJ's model: work/cdj_pause/SOURCE.md; tests/testdata/sim_source.txt + tests/source_check.py, --unit 0x0d, raw
ladder records through the real decode and input handler, a synthetic stick with the second unit's MDJ_KEYMAP.txt, the
first unit's five lines and MENU=B1:2336, and the same synthetic stick served on loopback as the other player's): the
keymap's count on a line of its own; MENU not applied on the LINK button, one line saying so; every key edge, LINK where
the LINK button was pressed, never MENU; the source and the browser's level after each of 26 steps (the top: TRACK,
PLAYLIST; a playlist; BACK one level up, to the row it came from; at the top the source's info, BACK again the deck
screen (the source and its level kept); TRACK, a load, BROWSE back where it was; LINK at its top, its info, never
another source; a playlist over LINK, a load from it, BACK on the deck screen back where it was, held 1.3 s the deck
screen since test player 6k (FINDINGS Addendum 98 §2; DECISIONS Q284: its top in 6i) and BACK there back where it was;
LINK again its top; USB its top, SHIFT+USB the same; a load and BACK twice to the top; a playlist's track loaded, BACK
twice to the playlists; since 6k a playlist opened, BACK held 0.5 s one level up, USB on that level its top); the loads;
play mode CONTINUE with the browser at the source's top, the next track of the list the playing one came from, and twice
from a playlist with the browser on the playlists, that list kept across CONTINUE's own load, and since 6k from the
other stick's list with the browser on the own stick; the other library fetched once, unchanged the second and third
time; the source LEDs (the source picked lit, the source of the track loaded lit too, solid since 6k, DECISIONS Q283:
blinking in 6i); the source changed only by its buttons, never LINK LOST; each info screen drawn where the source's top
is not (6k: 6i's check of two different shots passed without the feature, its independent check's L3);
tests/testdata/sim_source_nolib.txt on a stick holding MDJ_KEYMAP.txt alone (PLAY=B1:1580): the file read without a
library, its count on a line of its own, PLAY where it says, USB showing no library (its shot read since 6k: the
header's USB and the message in their colours; BACK there the deck screen), LINK the other player's stick; since release
A63's fix round (DECISIONS Q294: a CDJ lights the button of the source browsed, library or not) the USB LED lit there
while USB is the source picked, LINK's alone once LINK is, and the same session with no stick at all (source_check.py
--nostick) — 12 (11 until test player 6k), 5 (4 until the fix round) and 5 checks, host, ASan+UBSan with leak checks,
32-bit

### source_buttons.sim_arm
(l.962 until release A63)

the source buttons and the browser's levels as compiled for the unit (test player 6i: the player of the image under
qemu-arm, tests/testdata/sim_source.txt and sim_source_nolib.txt + tests/source_check.py as above, the last a second
time with no stick): the same checks

### linkhold.host
(l.964 until release A63)

the LINK source through the other player's silences and loss, and the network while a load reads from its stick (test
player 6i, FINDINGS Addendum 96 §3, §4; DECISIONS Q274; tests/linkhold_test.c, the player's own functions on loopback,
the other player played by the test, its file service over a synthetic stick with a long track, tests/synth_stick.py
--long 240): [1] the network step reads its own clock: the other player's beacons that waited while the main loop was
held 3.5 s are heard now, not 3.5 s ago (the second unit's seven losses, each after a LINK load); [2] a load from the
other stick holding the main loop over 3.2 s (its file service slowed): the other player hears our beacons all through
it (no gap over 1.5 s), we hear its, the network step ran inside the load, and the load's line says so; [3] on the sim's
clock: silent 5 s, LINK stays picked, its library kept, no LINK LOST, a load refused with its own toast; silent 10 s and
answering, nothing changes; unanswered, LINK LOST, the source still LINK, the library kept; heard again, browsed again
at its top, not fetched; [4] the source's info drawn, nothing in the log, its space (statvfs) read once an opening, not
each frame (test player 6k, FINDINGS Addendum 98 §4: 6i's independent check, CHECK_6I.md, its L4); since 6k also [2] the
network step on the main loop's thread only (the loader thread reads through the LINK client too: 6i's check's N8), [3]
nothing fetched in all of it (its L3), [5] the LINK LOST rule's thresholds with the other player's file service down
from the silence's start — silent 5 s and 9.5 s, no request and no LINK LOST, 10.5 s LINK LOST; no request while a load
is under way; answered with ERR, no LINK LOST, its probes said once; a peer that never replies, LINK LOST (its L1, L2's
N19, L5) — and [6] the device's way: USB pressed while the LINK job runs, the source stays USB and no toast names the
other stick; a probe unanswered after the library changed hands said as no answer (its L2's N4, L5) — and since release
A63's first step [7] the browser's covers over LINK (FINDINGS Addendum 99; DECISIONS Q289): a cover shown from a player
that answers; one that takes the connection and never replies holds a row at most MDJ_LINK_ART_US (250 ms; 2.0 s
before); none asked of a silent one; [8] the sync's measurement line fed a master's beats by the test, each packet's own
lateness with our clocks' drift taken out and a jump of the master's beginning a run again (6k's independent check L6);
since release A63's second step [9] the LINK job through mdj_job.h (DECISIONS Q290): a second request while it runs
refused, one job, its library once; since its fix round (FINDINGS Addendum 99 §5) [7] also that cover on show and USB
pressed: a first track without a cover shows none (the old one stood beside it), and a cover that did not come asked for
once a row, not at every frame — 31 checks (29 until release A63's fix round, 28 until its second step, 23 until its
first, 14 until test player 6k), host and ASan+UBSan with leak checks

### linkhold.x32
(l.965 until release A63)

linkhold_test as a 32-bit binary (test player 6i): its 31 checks (29 until release A63's fix round, 28 until its second
step, 23 until its first, 14 until test player 6k)

### linkhold.arm
(l.967 until release A63)

ARMv5 linkhold_test as compiled for the unit, under qemu-arm (test player 6i; its sockets, threads and clock as the
ARM926 build has them): its 31 checks (29 until release A63's fix round, 28 until its second step, 23 until its first,
14 until test player 6k)

### linkhold.tsan
(l.969 until release A63)

TSan (test player 6i): linkhold_test race-free with NO suppression — the network step run on the main thread (from its
wait for the load's job in the --net sim, as from the LINK client's requests in 6i) while the loader thread (since test
player 6k) and the LINK job's thread read through the LINK client and the file service's thread serves them; the other
player's thread (since 6k: 6i's text named a check of the hook's thread no leg ran and the file service's threads as the
client's readers, its independent check's L9; since 6k [2] counts the network steps by thread) — since release A63's
first step also [7]'s covers fetched on the main thread while the LINK job's and the file service's threads run — its 31
checks (29 until release A63's fix round, 28 until its second step, 23 until its first, 14 until test player 6k)
(setarch -R: ThreadSanitizer's fixed shadow layout and a randomized mmap base do not go together on newer kernels; the
leg's own process only)

## a track's load off the main loop, the sync's measurement (test player 6k, FINDINGS Addendum 98)

### loadoff.host
(l.972 until release A63)

a track's load off the main loop (test player 6k, FINDINGS Addendum 98 §3; DECISIONS Q285, Sander's "Yes, in the same
player": on the second unit a load held the main loop 1.22-3.00 s and the network went on 0 times meanwhile;
tests/loadoff_test.c, the player's own functions the device's way — the loader thread, the decoder a stand-in — and the
main loop's pass as main makes it, on loopback, the other player played by the test, a synthetic stick with a long
track, tests/synth_stick.py --long 120, its audio's reads and its file service's slowed to 1 MB/s): [1] a load from the
own stick: the main loop goes on through it, its passes, its frames (LOADING), the network step in each, the other
player hearing our beacons (no gap over 1.5 s), our Pro DJ Link status decided every 200 ms (no gap over 0.5 s), a
BROWSE turn acted on during it, the track at its cue point after it, the load's line; [2] the same from the other
player's stick, the network step on the main loop's thread only; [3] PLAY and HOT CUE 1 pressed during a load wait and
act on the new track in order (it plays, its hot cue A set), the jog's counts read meanwhile dropped; [4] a newer load
stops the one under way where it is (its frame index's scan told to stop) and loads, the reader held from the one
stopped to the newer one's start; [5] the stick pulled stops a load from it, not one from the other stick; [6] a load
that fails: no track, its toast, the keys that waited acted; a newer one refused at its start (AAC): the reader free
again; [7] CONTINUE's and TRACK SEARCH's loads off the main loop, playing once there; [8] BACK held 1 s the deck screen
by its reads' own times (DECISIONS Q284; 6i's check L6), 0.5 s one level up, BACK on the deck screen the browser where
it was, and during a load BACK, a short press, acted on past a key that waits (since release A63's first step: before,
no hold taken while its release waited behind it); since release A63's first step (FINDINGS Addendum 99; test player
6k's independent check, work/tp6k/patches/CHECK_6K.md): [9] AUTO CUE off, a track picked while another loads keeps the
deck before the first pick, playing or paused it stays paused (its M1; DECISIONS Q253), empty it plays at once; [10] the
load's line counts the main loop held as the load begins, the old track's unload in it (its L1); [11] a WAV over LINK
with a track in place has its sample rate read on the loader thread, the main loop going on and the track playing on,
refused above the player's rate with that track kept, its end meanwhile waiting for the read, a pick meanwhile taking
its place (its L2); [12] the other player's file service gone mid-load, in the frame index's scan (with its analysis,
and alone) and at the DAT: no track, the toast LINK: READ FAILED, NOT LOADED, no file opened after; the own stick's
reads failing mid-file: no track either (its L3); [13] the browser's and the sources' keys act during a load past a deck
key that waits, BACK held the deck screen (its L4); [14] the loading track's source lit, the LOADING screen, a waiting
load from the stick dropped at a pull, a finished job thrown away when a newer load or a pull came after its last look,
the stops in AUTO CUE's scan and between the job's files (its L5's mutants); [15] LINK pressed during a load shows the
other stick's library during it (its L8); since release A63's fix round (FINDINGS Addendum 99 §5; its two reviews) the
message of a load that failed seen by its pixels on the deck screen, the categories, a track list, the playlists, the
info and a source without a library, over none of their rows ([6], [12]), a pick refused at once (AAC, a rate the player
does not take) keeping the load under way and one that waits ([6], [17]), the other player gone at each file of a load
and its bytes broken off ([12]); [16] once a WAV's rate is there over LINK the reader held before the old track goes,
LOAD LOCK asked again, the track kept where the read got no answer, said on the screen; [18] settings changed during a
load on the track that was loading; [19] a load's files from its own player with a third one heard, a file asked for
during a rate read refused, BROWSE turned on the deck screen; [20] a damaged WAV over LINK (a chunk of 4,294,967,288
bytes): its load ends and the next pick loads (in the 32-bit builds it never did) ; since release A64 (FINDINGS Addendum
102 §5) [21] a rate's read over LINK broken off midway, the buttons while it is read, files that are not there, damaged
or compressed refused as they are picked, and [22] the lights of an empty deck — 80 checks (70 until release A64, 50
until release A63's fix round, 26 until its first step), host and ASan+UBSan with leak checks

### loadoff.x32
(l.973 until release A63)

loadoff_test as a 32-bit binary (test player 6k): its 80 checks (70 until release A64, 50 until release A63's fix round,
26 until its first step)

### loadoff.arm
(l.975 until release A63)

ARMv5 loadoff_test as compiled for the unit, under qemu-arm (test player 6k; its threads, sockets, clock and allocator
as the ARM926 build has them): its 80 checks (70 until release A64, 50 until release A63's fix round, 26 until its first
step)

### loadoff.tsan
(l.977 until release A63)

TSan (test player 6k): loadoff_test race-free with NO suppression — the loader thread (the source, its frame index, the
window, the analysis files, the deck, AUTO CUE's scan, the pre-rolls) against the main loop's pass (the keys, the
browser, the network step, the frames, the LINK job's poll), the LINK job's and the file service's threads, the other
player's thread; the load's hand-over (its state word, the join), its stop flag, the reader's hold — since release A63's
first step also a sample rate read on the loader thread beside the main loop and the decoder's stand-in, the file
service closed from the loader thread, a job held past its last look, since its fix round also the reader's step made as
the old track's decoder is joined, the file service's reads failing — its 80 checks (70 until release A64, 50 until
release A63's fix round, 26 until its first step) (setarch -R, as linkhold_test's leg)

### syncsum.sim
(l.978 until release A63)

CHANGED ON PURPOSE by test player 6l with the line itself, for a review of its own: the ten-second line that says how
well we follow the master (src/dj/mdj_syncsum.h; FINDINGS Addendum 100 §8; before it test player 6k's, Addenda 98 §5 and
99; tests/testdata/sim_syncsum.txt + tests/syncsum_check.py on a synthetic stick, tests/synth_stick.py --tracks 9 --long
40): BEAT SYNC to the sim's player 2 at 130 BPM, its beat packets up to 6 ms late (PEERJITTER) until 19 s, on time
after, our 128 BPM track — a line every 10 s while we follow, its fixed words, the master's number and name and figures
alone (no library); the first window, in which SYNC is pressed: our beat within 5 ms of the master's from the first look
that counts (release A65's skip), the correction the hold's; then the beats as the sim says it sent them put through
this checker's own version of the beat clock, and the line's classes of lateness, earliest and latest, the beats' real
length, moves, jumps and roughness wanted the same; the correction never over 0.25 %; on time, not one late, our beat
within 1 ms rms — 6 checks, host, ASan+UBSan with leak checks, 32-bit

### syncsum.sim_arm
(l.980 until release A63)

the ten-second line as compiled for the unit (test player 6k; its line and checker since test player 6l: the player of
the image under qemu-arm, tests/testdata/sim_syncsum.txt + tests/syncsum_check.py as above): the same 6 checks

## the library's memory and speed, one way to run a job (release A63, FINDINGS Addendum 99)

### libram.host
(l.984 until release A63)

the library's load and sorts take no heap block but the parse's own arrays (release A63's second step, its item 1;
FINDINGS Addendum 99 §2.1: zig's allocator maps a 64 KiB slab the first time a size class is used and keeps it, mlockall
locks it, and spd-02's, spd-03's and spd-05's small blocks took three classes nothing else used: the gate's BEAT SYNC
session +192 kB for good, its locked leg 15,356 of 15,360 kB on the gate VM; tests/libram_test.c on tests/bigpdb.py's
export, 600 tracks, 40 playlists): [1] the load's one malloc the page block, its arrays grown and trimmed by realloc,
nothing held after it but its seven arrays; [2] the four sorts no allocator call; [3] the results the slow lookups'
(each playlist's count, each track's names, each sort's order as qsort's on the rows), every block given back — 14
checks, host and ASan+UBSan

### libram.x32
(l.985 until release A63)

libram_test as a 32-bit binary (release A63's second step: zig's libc, the allocator the unit's player has): its 14
checks

### libram.arm
(l.987 until release A63)

ARMv5 libram_test as compiled for the unit, under qemu-arm (release A63's second step): its 14 checks

### mp3alloc.host
(l.989 until release A63)

mdj_mp3_open with an allocation refused (release A63's second step, its item 7; FINDINGS Addendum 99 §2.7: its 64 KiB
scan buffer was used without a check, a read into NULL: a fault with glibc, with musl a read error the kernel refused,
out of memory taken for a bad stick; tests/mp3alloc_test.c): [1] the scan buffer refused: the open fails (-1), its file
closed, no block held; [2] each of its three mallocs refused in turn, the same, and with none refused it opens and gives
every block back; [3] the same through mdj_src_open, as the player's load opens a source — 5 checks, host and ASan+UBSan

### mp3alloc.x32
(l.990 until release A63)

mp3alloc_test as a 32-bit binary (release A63's second step: musl, whose fread hands NULL to the kernel): its 5 checks

### mp3alloc.arm
(l.992 until release A63)

ARMv5 mp3alloc_test as compiled for the unit, under qemu-arm (release A63's second step): its 5 checks

### job.host
(l.994 until release A63)

one way to run work beside the main loop (release A63's second step, its item 5; DECISIONS Q290; FINDINGS Addendum 99
§2.5; tests/job_test.c, src/common/mdj_job.h, which the LINK library job and the loader both run through, each with its own
rule: the LINK job's second request refused, linkhold_test [9]; the loader's newer request winning, loadoff_test [4]):
[1] a job on a thread of its own, BUSY until its last act, joined IDLE with its result; [2] its stop word seen between
its steps, cleared by the next start; [3] no thread: run by its owner or given up, either way joined; [4] a hundred jobs
one after another — 4 checks, host and ASan+UBSan

### job.x32
(l.995 until release A63)

job_test as a 32-bit binary (release A63's second step): its 4 checks

### job.arm
(l.997 until release A63)

ARMv5 job_test as compiled for the unit, under qemu-arm (release A63's second step; its threads and its words as the
ARM926 build has them): its 4 checks

### job.tsan
(l.999 until release A63)

TSan (release A63's second step): job_test race-free with NO suppression — the job's result handed over through the
join, its state and stop words through mdj_thread.h's relaxed pair (setarch -R: ThreadSanitizer's fixed mappings)

### source.audio_stop
(l.1000 until release A63)

the audio thread's stop check (release A63's second step, DECISIONS Q290's one stop convention, src/common/mdj_thread.h; SAFETY
D5): its loop runs while MDJ_LOAD(a->au.run), the relaxed load of mdj_thread.h's pair (one load, no system call, no
lock, no allocation; before, a volatile read), and its body reads its stop word nowhere else. Every other use of the
word, the main loop's question and the four stores, the signal handler's among them, is the pair's too, and no word of
that name is set to 0 plainly, whatever what it is in is called: with a plain read the compiler may ask once and never
again, and none of the compilers' checks sees one

### linkreply.host
(l.1001 until release A63)

the LINK file service's READ reply in one piece (release A63's second step, its item 6; DECISIONS Q291; FINDINGS
Addendum 99 §2.6: the reply line and its bytes were two writes, and with Nagle on the socket the bytes waited for the
client's delayed ACK of the line, 41 ms a small READ on loopback; tests/linkreply_test.c, the player's own service and
client on loopback): [1] the wire unchanged, each reply read raw: OPEN's line, a small READ's, a 64 KiB one's, one over
the file's end and one at it (DATA 0), one cut at MDJ_LINK_MAXREAD; [2] 40 small READs (a cover's size) through
mdj_link_file_fetch on one connection: their bytes right, all within 400 ms (written apart, 1.65 s); [3] a 2 MiB file
through mdj_link_fopen's 64 KiB READs: right, within 600 ms; since its fix round (its reviews; FINDINGS Addendum 99
§5.3) [4] a client whose connection was closed at once asks once more, 10 ms later, and no more, a silent peer asked
once, and a cover's READ cut at the row's deadline as its OPEN is; [5] the service's four places: a fifth turned away, a
place given back before the next one is judged; [6] a reply that claims 2^32 + 5 bytes a failed read — 17 checks (9
until release A63's fix round), host and ASan+UBSan

### linkreply.x32
(l.1003 until release A63)

linkreply_test as a 32-bit binary (release A63's second step): its 17 checks (9 until its fix round)

### linkreply.arm
(l.1005 until release A63)

ARMv5 linkreply_test as compiled for the unit, under qemu-arm (release A63's second step; its sockets and threads as the
ARM926 build has them): its 17 checks (9 until its fix round)

### linkreply.tsan
(l.1007 until release A63)

TSan (release A63's second step): linkreply_test race-free with NO suppression — the file service's thread serving the
test's raw connection and the player's client, its 17 checks (9 until its fix round) (setarch -R: ThreadSanitizer's
fixed mappings)

### linksort.host
(l.1008 until release A63)

the other player's library sorted on the LINK job's thread, not on the main loop (release A63's second step, its item 8:
the efficiency review's ml-01, DECISIONS Q288; FINDINGS Addendum 99 §2.8; tests/linksort_test.c, the player's own
functions the device's way on loopback, tests/bigpdb.py's 4,000 tracks served, every qsort of the player's over the
library's tracks counted by thread; it built on release A63's base until the third step renamed the state, and both
failed there: §2.8): [1] LINK pressed, the library taken: sorted once on the job's thread, never on the main loop; [2]
the sort changed while the job ran: again on the main loop, once — 2 checks, host and ASan+UBSan

### linksort.x32
(l.1009 until release A63)

linksort_test as a 32-bit binary (release A63's second step): its 2 checks

### linksort.arm
(l.1011 until release A63)

ARMv5 linksort_test as compiled for the unit, under qemu-arm (release A63's second step: the LINK job's thread, the
sort, the main loop's poll as the ARM926 build has them): its 2 checks

### linksort.tsan
(l.1013 until release A63)

TSan (release A63's second step): linksort_test race-free with NO suppression — the LINK job's thread, the file
service's, the main loop's poll and the library handed over (setarch -R: ThreadSanitizer's fixed mappings)

### cost.library_build
(l.1018 until release A63)

brbench builds for ARMv5 with symbols, and its four synthetic exports (tests/bigpdb.py: 4,000 tracks over 200 artists
and 300 albums, 50 playlists of 80; the same over 2,000 artists and 2,000 albums; 4,000 tracks with the parser's caps of
playlists, 256 of 64 entries, 16,384; one track, whose load is the bench's start: libmad's tables, 21 M)

### cost.library_sort

the sort of 4,000 synthetic tracks by title (mdj_lib_sort; the efficiency review's spd-02, the rows sorted through
pointers): $BSO ARM instructions (5 M to 30 M, the bench saying what it sorted; 109 M before it, zig's qsort moving
484-byte rows byte by byte)

When it fails: the sort of 4,000 synthetic tracks costs $BSO instructions (not 5 M to 30 M), or the bench does not say
it sorted them

When it fails: the sort of 4,000 synthetic tracks: armcount gave no count ('$BL', '$BS')

### cost.library_load

the load of 4,000 tracks over 2,000 artists and 2,000 albums (mdj_lib_load; spd-05, the names through sorted (id, index)
pairs): $BNL ARM instructions, the bench's start (a one-track load) taken off (20 M to 70 M; 99.5 M before it)

When it fails: the load of 4,000 tracks over 2,000 artists and 2,000 albums costs $BNL instructions (not 20 M to 70 M),
or the bench does not say it loaded them

When it fails: the load of 4,000 tracks over 2,000 artists and albums: armcount gave no count ('$BN', '$B1')

### cost.playlist_frame

the playlist list's frame at the parser's caps, 256 playlists of 64 entries, as the player draws it (app_draw; spd-03,
the counts made once at the load): $BPF ARM instructions (0.1 M to 1.0 M; 2.2 M before it, every row's entries counted
each frame)

When it fails: the playlist list's frame at the caps costs $BPF instructions (not 0.1 M to 1.0 M), or the bench does not
say it drew them

When it fails: the playlist list's frame: armcount gave no count ('$BP0', '$BP10')

### cost.browser_frame

the browser's frame over 4,000 synthetic tracks as the player draws it (app_draw; spd-01, text drawn by its set bits,
and spd-04, no clear before the browser's own fill on the panel's 480x272): $BBF ARM instructions (0.1 M to 0.7 M; 1.03
M before them, spd-04 alone undone 0.74 M: the limit was 0.8 M until release A63's fix round, its second review's L3)

When it fails: the browser's frame over 4,000 tracks costs $BBF instructions (not 0.1 M to 0.7 M), or the bench does not
say it drew them

When it fails: the browser's frame: armcount gave no count ('$BB0', '$BB10')

When it fails: the library's and the browser's costs on the ARM926 (release A63's second step): brbench did not build

## the player's files and their folders (release A65, FINDINGS Addendum 108)

### source.folders

Where the player's files lie, and who may include whom: tests/files_check.py on src/. src/common/ is what a program without a
deck could use as well: a file in it includes nothing but its neighbours, and nothing in it knows app_t, the player's state.
src/dj/ is the player, but for its beginning, src/mdj_player.c. Beside that one lie only what is borrowed (mp3/, dr_flac.h) and
the two files that the images' builders name (atomics.c, atomics_mt.c); there is no other folder. The program's own parts are
src/dj/app_*.h: they alone, and mdj_player.c, know app_t, and each is included once, by mdj_player.c or by the part that lists
it, and by none of the tests, the benches and the on-box tools. No file is empty, and none is there that nobody includes.

The last line says how many files each folder has, and the parts in the order in which they are included, in brackets those that a
part lists as its pieces; the check pins it. So
it holds all that "source.nine_files" held from release A63 to A64, when these files lay in one folder (Addendum 99 §3).

What it does not see: whether a file lies in the right one of the two folders, but for what it includes.

### folders.self

tests/files_check.py on a copy of src/ with one mistake at a time: an include from common/ to the deck or to the program; app_t in
a file of common/, in the deck and in the borrowed MP3 decoder; a file beside the player, a new folder, a file that nobody
includes, an empty one, an include that leads nowhere; a part of the program that is taken twice, by the deck or by a test, and
two parts in the other order. Each is told in the words of its rule, and a comment that names app_t is no matter.

## lengths no file should have, nothing left outside a run's folder (release A63, FINDINGS Addendum 99)

### badlen.host
(l.1039 until release A63)

a length no file should have never keeps a load busy for ever, nor reads past the file (release A63's fix round, its
review's findings 1 and 7; FINDINGS Addendum 99 §5.1: on the unit long is 32 bits, so a chunk length near 2^32 moved a
WAV's or an AIFF's walk on by nothing or back, and the loader's thread never came back; tests/badlen_test.c, the
player's own readers, each case under an alarm): [1] a WAV's and an AIFF's chunk with the review's eleven lengths and
more, opened or refused, and through the rate asked before a load; [2] a WAV whose sound says 2 GB or more, as long as
the file; [3] 65,536 empty chunks, no more; [4] an AIFF's sound begun past the file, a format chunk too short; [5] a
FLAC that says 2^36 - 1 frames, its deck screen's minute ticks; [6] an MP3 of 2 GB; [7] a phrase entry that wraps its
offset; [8] every length of an analysis file's tags, [9] of a library's pages — 15 checks, host and ASan+UBSan

### badlen.x32
(l.1040 until release A63)

badlen_test as a 32-bit binary (release A63's fix round: the build whose long is the unit's, where the walk never
ended): its 15 checks

### badlen.arm
(l.1042 until release A63)

ARMv5 badlen_test as compiled for the unit, under qemu-arm (release A63's fix round): its 15 checks

### src.lengths_x32
(l.1044 until release A63)

audio-reader fuzz as a 32-bit binary, with lengths near 2^31 and 2^32 (release A63's fix round; its own header asked for
the 32-bit build since Addendum 41, and l.232 has none; FINDINGS Addendum 99 §5.1): tests/src_fuzz.c --lengths, each
such length in both byte orders at every second byte of the header region of a WAV, a FLAC, an AIFF and two MP3s, then
500 mutations of each, through the rate, the open, the decode and the seeks, 30 s at most a file: no crash and every
reading ends

### src.lengths_asan
(l.1045 until release A63)

the same lengths under ASan+UBSan, 60 mutations of each file (release A63's fix round; with -DNDEBUG, as zig builds the
unit's player: dr_flac's assertions, which a damaged metadata length breaks, are not in it; l.232 keeps them)

### private.no_leftovers
(l.1046 until release A63)

nothing read or drawn from the private export is left outside a run's own folder (release A63's fix round; its second
review's N5: tests/pdb_read.py, tests/ui_test.c and tests/parser_fuzz.c left a list, two pictures and a piece of it in
/tmp; the first runs under nowrite above, l.219 and l.220): nowrite refuses a script that opens a file to write, and
pdb_read.py writes the one its argument names; ui_test and parser_fuzz, their every fopen for writing held to the run's
folder, write four pictures there and leave nothing else; no test or bench program names a fixed file of /tmp

### private.fixed_names

No test, bench or generator gives a file in /tmp or /var/tmp a fixed name: each string of the source is read, also one
that a variable holds, one that snprintf fills in and one beside a template on its line, which private.no_leftovers' own
look at the text does not see (the review of release A63's fix round, its note 7). The folder by itself counts too,
where its line does not say that a name is made there or that it stands in for TMPDIR: it is joined to a name somewhere.
What may stand there is listed with its reason, and the list's size is pinned.

## release A64, the screens (FINDINGS Addendum 103; DECISIONS W65)

release A64, the screens (FINDINGS Addendum 103; DECISIONS W65): their checks stand after the others, so that the line
numbers cited above stay valid. The sticks are made up (tests/screens_stick.py), the approved pictures in
tests/screens/. A failure shows the test's own last lines: the reasons, and how to see old and new side by side

### screens.pc

screens.pc: the 51 screens of the picture book are the approved ones, pixel for pixel, and what can be read on them is
what the player knew (tests/screens.py; FINDINGS Addendum 103)

### screens.x32

screens.x32: the same from the 32-bit player

### screens.arm

screens.arm: the same from the ARMv5 player that goes into the images, under qemu-arm

### screens.faults

screens.faults: the test tested: 29 faults painted into finished pictures, each found by the picture, and by the second
look where it changes a value; and five ways round Sander's approval, each refused, and his words kept for a picture
that he sees later (tests/screens_faults.py, tests/screens.py)

## release A64: the player against damaged files (FINDINGS Addendum 102)

release A64: the player against damaged files (FINDINGS Addendum 102): its legs added here, after the fix round's, so
that the line numbers cited above stay valid. Their inputs are synthetic (tests/testdata, tests/bigpdb.py,
tests/synth_stick.py, and what the tests make, all in $W). san64 OUT TEST.c: that test under ASan+UBSan, libmad's
objects built once

### parts.host

the one reader for a file's length, its parts and its numbers (release A64, FINDINGS Addendum 102 §2: src/common/mdj_parts.h,
which took the place of ten walks and four whole-file readers; tests/parts_test.c): numbers in both byte orders; a file
of 2 GB and more refused, a maximum held before a byte is allocated, the reason of a failed read kept, nothing left open
or allocated; the parts of a file by lengths of 0, 1, near 2^31 and 2^32; no more chunks than the maximum, and one seek
for chunks that follow each other; 60,000 random files against a second, plain walk, the analysis files among them read
from an open file as well — 26 checks, host and ASan+UBSan

### readers.host

every file is read as release A63 read it (release A64, FINDINGS Addendum 102 §2; tests/readers_test.c against
tests/testdata/readers_a63.txt, the digests that release's own readers gave): what the player's readers make of 13
synthetic files (WAV, AIFF, FLAC, MP3, .DAT, .EXT, .2EX, a cover, two libraries) and of 200 damaged copies of each, the
sound's frames, the grid, cues, waveforms, phrases, the write-back's bytes, the library's rows and the cover's pixels,
on the host and under ASan+UBSan; the few kinds of damaged files that are read otherwise on purpose are named in the
test and counted

### limits.host

nothing in a file, nor what the other player says of one, uses up the memory (release A64, FINDINGS Addendum 102 §1;
docs/SAFETY.md D4; tests/limits_test.c, the player whole, every block of its sources counted): [1] the three analysis
files at their maximum and a byte over it, the message whole on the deck's screen by its pixels; [2] all of the player's
memory, 33 MB of the 35 there are: good tracks of up to 5 hours beside two full libraries with nine cue points set,
damaged files that ask for the most they can, a library that comes later, what is given up and in which order; [3] a
WAV's and an AIFF's channels, and rubbish after their format; [4] a FLAC's seek table, its metadata blocks and rubbish
in their place; [5] an MP3's index; [6] a cover's size and its planes; [7] a library's tables; [8] a cue save that finds
another file, or whose reads fail, and what it takes; whether one may be made at all, found out without any memory; [9]
a phrase tag at the end of its file, a 3-band entry above 127; [10] a settings file and a keymap too long to be read on
the main loop — 62 checks, host and ASan+UBSan

### aulog.lost

the sound never stops for good unnoticed (release A64, FINDINGS Addendum 102 §3; docs/SAFETY.md D5; tests/aulog_test.c
--lost, the player's own audio thread on the stand-in PCM): its writes failing or its open refused, for a while or for
over a minute, the output is opened again at once and then once a second, muted meanwhile, no stdio and no allocator
call on the thread, the deck's lock free, so PLAY and the screen go on; NO SOUND: OUTPUT FAILED, TRYING AGAIN and SOUND
IS BACK whole on the screen, by their pixels; an underrun as before; the digital out goes on after an error, and
prepares nothing when it is only full; a failed start, or one failed write of the power-up signal, gets that signal and
the headphone amplifier later; underruns without an end count as lost after two seconds — 19 checks, host and
ASan+UBSan; and the main loop says it in each pass, under no condition

### libcut.host

a library cut short says so (release A64, FINDINGS Addendum 102 §4; tests/libcut_test.c, the player whole on libraries
made in it): one at every limit, no message; more tracks, playlists, entries, artists, albums, keys or covers than fit,
a playlist of 3,000, a file that breaks off or has no track left, no memory, the other player's library over LINK: the
message whole on the browser's, the empty and the loaded deck's screen, the lists' heads and the info, by their pixels,
the numbers in the log and no name of the library there — 19 checks, host and ASan+UBSan

### damaged.x32

the same five tests as 32-bit binaries (release A64: the build whose long, size_t and pointers are the unit's)

### damaged.arm

the same five as compiled for the unit, under qemu-arm (release A64)

### damaged.tsan

TSan (release A64): the output lost (aulog_test --lost: the audio thread's word and its message against the main loop)
and the other player's library cut short (libcut_test: the LINK job's counts) race-free with NO suppression

### source.file_sizes

no long for a size or a place in a file, and none cut to 32 bits unseen (release A64, FINDINGS Addendum 102 §2; on the
unit a long has 32 bits, and a damaged length near 2^32 kept in one sent a walk back for ever: Addendum 99 §5.1):
tests/filesize_check.py reads the player's readers, its own test of itself with it; and clang, for the unit's chip,
finds no implicit conversion from 64 to 32 bits in them or in what loads a track (-Wshorten-64-to-32, tried on one it
must find; filesize_check.py --cut looks through what it says, by the same list of readers, whatever folder they lie in)

## test player 6l (FINDINGS Addendum 100): a synced deck that holds its tempo

test player 6l (FINDINGS Addendum 100): a synced deck that holds its tempo. Its legs added here, after release A63's, so
that the line numbers cited above stay valid. Each test runs as the others of its kind: on this machine, under
ASan+UBSan, as 32-bit code and as the unit's ARMv5 under qemu-arm, the number of its checks pinned

### tclk.$k

the unit's kernel clock turned into true time, $k (src/common/mdj_tclk.h, FINDINGS Addendum 100 §3; tests/tclk_test.c): a clock
2.34 % slow, a right one and one 1 % off against 44,100 frames a second, found from the DAC's frames in two windows that
agree; an xrun, a reopen, wrong counts; true time without a step where the factor changes

### beatclk.$k

our clock of the master's beat and the log's line about it, $k (src/dj/mdj_beatclk.h, src/dj/mdj_syncsum.h, FINDINGS Addendum
100 §6, §8; tests/beatclk_test.c): early packets believed, late ones doubted; rough masters told from punctual ones;
jumps, loops of 3/4 beat, silence, odd tempos; 24 hours of a steady master late in four ways, a CDJ's 3 ms raster at
fourteen tempos; every packet twice, and beats held back and let go together (the review's L2, §16): no witnesses of
their own; three million random packets

### grid.$k

the beat grid before a track's first beat, $k (src/dj/mdj_engine.h, FINDINGS Addendum 100 §10; tests/grid_test.c): the beat
before a frame, after it, the phase and the number against their plain definition on 1,200 grids; QUANTIZE and BEAT JUMP
there

### beatplan.$k

what is to become of our next beat for the other players, $k (FINDINGS Addendum 108 §11; tests/beatplan_test.c, which asks
app_beat_decide itself). Once a pass the main loop finds the beat that is heard next, and decides: it goes to the beat
thread, the one that waits there gets another time, that one is taken back, or nothing. A mistake there is seen only by
the player that follows us: a beat that goes twice, or as late as a stall. So each reason has cases of its own here, at
its very bounds: the 40 ms ahead and the 5 ms after, a loop's turn, a jump, another track, a beat that is about to go,
and one that the clock's estimate has passed, not heard yet, held or superseded. And how the plan is written down, what
of it is counted and said once; and what the beat thread is told, also where it has taken the beat already. That whole
sessions send the right beats is for `syncclock.$k` and `beats.*`.

### aurules.$k

the audio thread by ten rules, $k (FINDINGS Addendum 108 §13; tests/aurules_test.c). All that SYNC, QUANTIZE and the
beats for the other players know of time comes from this thread: which frame the DAC plays now, and how much later than
it is rendered a sound is heard. A mistake there stands on no screen; it is heard, as a beat that is off. So the
player's own audio_thread runs here on a stand-in sound card, which runs dry, fails, is lost and comes back, takes a
write in part or not at all, and refuses buffers; the digital output beside it does the same. Round it a main loop asks
for other buffers, and decks jump, stop, loop, come and go, all by dice. The track's frames say their numbers, so what
the card plays says by itself where the deck was. The rules:

- **clock:** the output clock names the frame that the DAC plays; while the DAC stands it names none;
- **ahead:** it also names the frame that comes first behind a jump still queued, and when;
- **depth:** the deck and the main loop are told how much later a sound is heard, by the buffer that the card has now;
- **left:** a jump that was timed for what is queued takes nothing of it back;
- **mute:** after a failure and after an underrun the outputs are muted before the next sound, live again after 0.3 s of
  clean sound and not before; at the end they are muted;
- **repair:** a card that was opened again gets its DAC repaired before it gets sound;
- **opened:** a card that plays is opened again once for each time that the main loop asks, and never by itself;
- **idle:** after two writes that took nothing no third one comes without a sleep between them;
- **mirror:** what a jump takes back from the DAC's queue is taken back from the digital output's too;
- **lost:** the main loop is told that there is no sound, and that it is back.

The host's build gets 2,000 runs of 20 s, each of the others 100, and every rule has to have been asked. A quarter as
many follow with SLIP on, where a held hot cue lets go by itself in the middle of a period. The clock is the test's own. So it does not see how fast the thread is on the unit, nor whether it comes in time there.

### syncclock.$k

BEAT SYNC between two units on their slow clocks, $k (FINDINGS Addendum 100 §7; tests/syncclock_test.c on
tests/two_units.h: the player's own code on both, what each DAC plays known): the clock in every sum, a steady master of
three kinds, its moves (a jump of its beat slid in: within 5 ms of it 2.0 s after the second packet, by an even bend and
no more; release A65, DECISIONS Q309), packets lost, SYNC pressed with the deck off the beat (on it from the first beat
heard 0.09 s after), beats never posted, the log's lines

### syncdeck.$k

a synced deck as the DJ meets it, $k (FINDINGS Addendum 107, since release A65, and Addendum 100 §9, §10, §16, §17;
DECISIONS Q297, Q309, Q311, Q312; tests/syncdeck_test.c). SYNC on a deck that plays, at 80, 126 and 174 BPM, in CDJ mode
and VINYL, MASTER TEMPO on and off, by the button and by a mixer: one skip of half a beat at most, no hole, no bend.
PLAY on the beat from anywhere in a track, in five ways to start, and never from before its place: it waits for the beat
or starts further on; PLAY, CUE and every other key while it waits; the next track from its very first frame; PLAY out
of PAUSE's brake, a slip pause's too; PAUSE and PLAY in a loop with SLIP on: the loop goes on on the beat, and after
EXIT the track is on it; TRACK SEARCH back, and a deck the DJ has stopped (PAUSE still brakes it, CUE is held) stands.
Let go of by a hand, out of a scratch, a backspin, a touch the main loop missed, REV, a CUE preview or an uneven loop:
on the beat again, from the right place at once; with SLIP as before. SEARCH let go: as with PLAY. A nudge, a bend or a
hot cue off the beat is the DJ's own timing, and stays through PLAY, a new track, a loop and the master's moves until
SYNC is pressed; so does a nudge in a loop in SLIP, for the track behind it has it too. A hot cue that starts a paused
deck, as PLAY, with QUANTIZE and without; RELOOP that starts one, never waiting. On a deck that plays: with QUANTIZE on
and off, a jump that waited for its place in the beat, one in the middle of a slide. A loop that has come to run beside
the beat, halved without QUANTIZE or by a jump of the master's: left alone while it runs, on the beat as it is left. A
master far from the deck's tempo, to +100 % and beyond; SYNC off out there; a track without beats; the PLAY flag of our
own status; our deck giving MASTER up, which skips onto the new one's beat, and the lamp of SYNC on the MASTER deck. An
ACTIVE LOOP that the DJ has left does not begin again because the skip puts the deck back before it, one that he goes
back to does, and PLAY from just before one is in it wherever that start lands. A master that gives no beat as our deck
starts, and does seconds later: a slide then, no skip. The skip and the start through the window of decoded sound, with
no hole: also RELOOP into a far loop, a far hot cue while the decoder is late, and SLIP's way back from afar. The keys
the 1 ms reader acts on by itself, which never ask for the time; the BPM, BPM SYNC, the grey SYNC and every message of
the sync read back from the pixels. SYNC and QUANTIZE together (part both, DECISIONS Q310): a hot cue that waits on a
deck in SYNC, with SYNC, PLAY, CUE, a hand on the platter and the master's jump meanwhile, after a nudge and in SLIP; a
halved loop, in it and as it is left; the deck never leaves the master's beat by it. A hot cue out of a loop that runs
beside the beat: it sounds whole, and the deck slides over; held in SLIP the track comes back where it would have been.
A hot cue held in SLIP on a deck that is paused in CDJ mode: the cue is on the beat, and so is the track after it, with
no skip; in a slip pause the track is on it already. Held on, a hot cue lets go by itself after its beats, on the beat
too. REV and off again: with QUANTIZE both turns are on the beat and nothing skips, without it the skip comes. REV in
SLIP that is over by itself, begun while the deck plays and from a pause: on the beat, no skip. SLIP switched off in a
slip; LOOP IN in a loop in SLIP, and nothing moved; an end of a loop moved by 33 ms: not pulled in it, and on the beat
out of it; CUE and PLAY out of one, which end the slip too; a scratch in SLIP's loop. A deck whose sound comes seconds
late waits for it and for the beat, and PLAY, CUE, SYNC off, the stick pulled or ten seconds end that

### syncnet.$k

three of our players on one network, $k (FINDINGS Addendum 108 §14, §15; tests/syncnet_test.c): the harness of
syncclock.$k and syncdeck.$k with a third unit, and every datagram by its address. Two units cannot show what reaches
the first of the others alone. Here each of the three sends its status to both others and knows both, and two decks in
SYNC follow the third on its beat. A KEY SHIFT, which Pro DJ Link does not carry, is known to the others at once by
our own beacon. Whatever has come before a pass is taken in with it. And a pass of the main loop that is held up, past
a beat that was not posted yet or until shortly before one, sends no beat at a wrong time.

And two devices with one number. Two players that were alone, and so both player 1, get a cable between them: one
takes another number, and if it was MASTER it is that no more, says so on the screen and in no status after it, plays
on, and can be MASTER again. Two halves of a network are joined, or a CDJ comes whose number is fixed and is our
MASTER's: every deck in SYNC stays on the MASTER's beat until that one has given its number up. Then one of them is
MASTER, at its tempo, and the others follow it, also where two would take it in the same moment; no screen says that
SYNC is off. The newcomer's beats, its KEY SHIFT and its stick are not taken for the MASTER's, and when it asks for
MASTER the first one of that number does not get it. Of two devices that keep one number for good the MASTER is
followed, whichever is heard first, and also where our own main loop stands still for 1.1 s. And how soon a player
that goes on from another address is followed again: after a second at the most

And the MASTER changes hands while a deck in SYNC is in a loop in SLIP and has been pushed off the beat there (Addendum
107 §3f): by the MASTER key of another deck, and because a CDJ has the MASTER's number, where another deck takes over or
that one itself. It stays where the DJ has put it, at its tempo. Out of the loop its track is where it would have been,
the push with it, and nothing skips; with SYNC off and on it is on the beat of the new MASTER

### deckskip.$k

what BEAT SYNC needs of the deck, $k (release A65, FINDINGS Addendum 107 §6; tests/deckskip_test.c, src/dj/mdj_deck.h): the
skip's soft edge to the sample, 43 frames down from the frame heard last, 2 of silence, 43 up, and the track from the very
frame it is to be, at four speeds, 44.1 and 48 kHz, with MASTER TEMPO and KEY SHIFT, no step in it larger than the
sound's own; a start after a counted silence, on the very frame it is due and with the track's first one, whatever the
period; in CDJ mode too it is silent, though VINYL went off in SLIP PAUSE before, or goes off while it waits; the
silence of a deck that a hand lets go of from a stand, until it is aimed or 60 ms are over, and who keeps none; which
loops are whole beats; a skip in a loop and with SLIP, whose track goes to its own nearest beat; an ACTIVE LOOP: put on
its start or up to 93 ms before it, by a hot cue or for PLAY, the deck takes it, with MASTER TEMPO as without; put over
its in-point it is in it, put back before one that it has passed it plays over it, and whatever else takes the deck back
makes it a new one; what a spin-up costs, and with MASTER TEMPO the line on which the deck is all through it

### slipkeys.$k

SLIP, the hot cues, the loop keys and REV as a CDJ-2000NXS2 has them, $k (release A65, FINDINGS Addendum 107 §3d,
DECISIONS Q318; tests/slipkeys_test.c, src/dj/mdj_deck.h): where the music is after each key. A hot cue pressed while
PLAY spins the deck up, or while PAUSE brakes, plays at its tempo at once. PAUSE while the deck spins up, or while the
platter still spins after a hand, is a slip pause in SLIP and VINYL mode: PLAY goes on where the music would have been.
But in a loop from where it stood, and the loop with it: with EXIT the music is on its track in VINYL mode, on a line
that began with that PLAY in CDJ mode, after pauses of 0.3 to 3 s. SLIP switched on while a loop runs begins a slip
there, from the frame that is heard, and forwards with REV on too. VINYL switched off under a hand has the deck back on
its track at the switch, and switched off in a slip pause it ends the slip; switched on under a hand, KEYLOCK on too,
the hand holds the track where it is heard. A hot cue held in SLIP and scratched: it goes on when the hand goes first,
and the hand has the track when the button does. With a START TIME the deck spins up when a hand leaves the platter
standing, or turning backwards, and is at its tempo at once when it leaves it turning forwards, SLIP on or off. A hot
cue on a deck that stands, paused, on its CUE point or as a load leaves it, is PLAY for the track as well: after it the
music goes on from where the deck stood, and in a slip pause where it would have been; in SYNC both set out on the beat.
A hot cue held in SLIP lets go by itself after as many whole beats as fit into 2 s of music, four at most, at ten tempos
from 50 to 175 BPM, to the frame, whatever the fader says, scratched meanwhile or not; its button does nothing then; and
a hot loop does not loop there. So it is with one that lies 55 s ahead or 70 s back, through the player's own window
(dj/mdj_pcm.h): the sound for the way back is there, with the platter pushed or the track put on the beat by BEAT SYNC
meanwhile too. A push of the rim, PITCH BEND and the fader go for the track behind a slip as well: after a loop or a
held cue the music is where a deck without SLIP is that had the same done to it. REV with QUANTIZE on turns the deck
round on the next mark of its beat, a whole, a half, a quarter or an eighth, and back so again, on a press just past one
as if it had been on time, in a loop, with KEYLOCK and in SLIP, whose track comes back on a mark too; pressed once more
before that it does not turn; another key ends the wait, and the deck turns with that; a hot cue's button let go in that
time, or SEARCH behind such a button, does not leave the music at the cue; from a pause, with QUANTIZE off and without a
grid at once. REV in SLIP that nobody switches off is over after eight beats of the track, at seven tempos from 50 to
175 BPM, to the frame, in a loop too, which runs on forwards; its key begins it anew then; a slip pause, SEARCH, a hot
cue and a loop in it; a hand on the platter and off again ends it, forwards, but not with SLIP off, nor in CDJ mode;
from a pause the beats count from PLAY; with SLIP off it goes on. The CUE point goes to the start of each loop that he
makes, by LOOP IN alone and with LOOP OUT, AUTO LOOP, BEAT LOOP, CALL and an active one, halved and doubled too: CUE
stands there, and PLAY runs in the loop; not of a hot loop, nor with RELOOP; BEAT JUMP moves it along with the loop;
nothing of it goes to the stick. LOOP IN and LOOP OUT in a running loop: the jog moves that end of it, 5 ms a degree in
steps of 1/150 s, by the rim and the top, in both jog modes, and a press of SEARCH one step; the start 0.4 s either way
at most, the end up to the track's own, and back to a loop of 13 ms; the loop sounds on, with no step in the sound
larger than a fade's; in SLIP the track is where it would have been; the same key, EXIT, CUE, PAUSE, a hot cue, another
size or 10 s without a hand end it, and the other key takes the other end; a hand that still lies there does not hold
the music. Where the track ends behind a slip (§3g), a slip pause, a loop, a held hot cue, REV or a hand: SLIP's lamp
blinks until then and no longer, what is heard goes on, and what ends the slip puts the deck on the track's last frame,
silent. A deck that has played its track through (§3h): PLAY does nothing; CUE goes back to the CUE point; a hot cue
plays from its place, and in SLIP the deck is back at the end; from SEARCH back, and from a hand that turns the platter
back, it plays on by itself, in SLIP too, and into an active loop; a hand that lies there or pushes, the platter by its
rim or in CDJ mode, and SEARCH forward, do nothing, and CUE finds the CUE point after them; with KEYLOCK, AUTO LOOP,
LOOP OUT, RELOOP and REV do their work up to the last 15 ms that are heard of the track, though the clock has come to
its end by then; one that he had paused stays paused; REV and PLAY play backwards from there. A running loop that gets
another size by 1/2X, 2X, BEAT LOOP or an AUTO LOOP button: with QUANTIZE on the music plays on, with it off it is back
at the loop's start at once, from four places in the loop and at the very frame at which a pass ends, and in SLIP on its
line after EXIT all the same. A loop longer than what is left is cut at the track's end and goes round there, forwards
and with REV, and keeps the size that was asked for: 1/2X, 2X and BEAT JUMP go by that; so do a hot loop and a memory
loop that end behind the track, a track that turns out shorter than its file had said, and an AUTO LOOP button in the
last frames of a pass; without room for the shortest loop there is none; LOOP OUT after the end does nothing. CUE, LOOP
IN and a new hot cue behind the grid's last beat go to that beat with QUANTIZE, as far as it reaches, and lie where the
key was pressed further on; a point that CALL finds behind the end puts the deck and the CUE point on it; and PAUSE
never leaves the deck behind it. On a track of 1 to 8 frames, with SLIP and a start timed by BEAT SYNC, the render comes
to an end

### loadsync.$k

the MASTER's track changes while another player follows in sync, $k (DECISIONS Q298; FINDINGS Addendum 100 §9;
tests/loadoff_test.c's sync part: real loads on the loader's thread): CONTINUE and TRACK SEARCH, that player is MASTER
while the next track loads, and it starts on that player's beat, a hand on the jog or not (§16); TRACK SEARCH on a deck
the DJ has stopped leaves the next track standing, and so does the end of its own track (§17)

The load's end is put a quarter of a beat before or behind the beat, for where it falls by itself hangs on this
computer. So each start is one that waits for the beat, and is on it to 0.2 ms (0.04 measured). And the one case in
which it does not wait is made on purpose: the beat was there 1.5 ms ago as the sound of the next track is ready. Then
that track starts at once, never early and at most 3 ms late; 4 ms after the beat it waits for the next one
(MDJ_SYNC_NEAR_US; Addendum 108 §16)

### loadsync.tsan

TSan (test player 6l): the same loads race-free with NO suppression, the next track lined up with the master by the main
loop while the loader's thread ends

### beatclk.real

a real CDJ-2000nexus and a real DJM-2000nexus as master, from Deep Symmetry's public captures (the packets section 6
unpacked; FINDINGS Addendum 100 §6; tests/beatclk_test.c's real part): our deck follows them, its tempo within 0.15 and
0.05 %

### plnet.priority

the beat thread's priority lies between the 1 ms reader's and the audio thread's, asserted where the player is built
(test player 6l, FINDINGS Addendum 100 §5): one above or below them does not compile

### threads.one_cpu

The unit has one processor, and since test player 6l the beat thread runs on it at SCHED_FIFO 45: above the main loop
and the 1 ms reader, below the audio thread. A thread up there that did not sleep would stop the rest. The other checks
run on several processors, where such a thread has one for itself and nobody notices, and many of them without the
priority. Here four tests run on one processor (taskset), the priority really given: plnet_test, in whose words the
kernel must report SCHED_FIFO 45 for the beat thread; beatwait_test, whose waits fail in four ways; rdmain_test, the 1
ms reader beside the main loop; and loadoff_test's sync part, a track loading while a master is followed. Each must
pass, with as many checks as in its run on all processors.

The beat thread goes before the test itself there. With coarse timers it reads the clock for the last 3 ms before a
beat, and the test sees nothing until the beat has gone. It still tells a thread that is late by itself from a machine
that made it late: the kernel counts how long a thread has run, and this one had the processor all the while. A thread
that drops late beats, one that is 1.5 ms late, and one that is late two times of three are told as on many processors
(FINDINGS Addendum 108 §12.6).

Before it became a check the same tests ran so by hand on the gate VM, as root (2026-12-22): all passed, and the beat
thread took 0.8 ms of processor time in 246 ms with beats to send. What it does not see: the unit's own kernel, and how
fast its processor is. FINDINGS Addenda 100 and 101.

### sync_faults.self

the sync's tests, tested (test player 6l, FINDINGS Addendum 100 §11, and release A65, Addendum 107; tests/sync_faults.py
+ tests/testdata/sync_faults.txt, 310 faults, the reviews' among them; all of them still have their place in the source,
and here one of each kind is planted): 44,100 frames a kernel second, raw times, the cable delay back, no priority, no
nap, a beat thread that polls, a claim that is not heeded, one late packet or a jump believed at once, A63's phase, PLAY
not moved, a nudge pulled back, a BPM cut off, a beat on the file's first frame, a deck pulled about at the bound of its
range, a spin-up not reckoned with, a preview pulled, the pause judged for the sound, one beat's two packets for two, a
lurch, a deck that PAUSE brakes started by itself, one aimed with the tempo of the moment, a skip without its soft edge,
the wrong place heard first as a hand lets go, PLAY from before its place, a slide in half its time, a dead fader on a
track without beats, a deck that waits for the beat and says that it stands, a loop beside the beat slid back while it
runs, an ACTIVE LOOP just left that begins again, a skip seconds after a start, a beat for the others that takes the
place of one about to go, one at each turn of a short loop, one as late as a stall: each caught by its test

### oldkernel.programs

tools/oldkernel/ runs 24 of the player's tests on an emulated ARM926 with a Linux kernel of the unit's time (2.6.32),
whose clock is made to run as slow as the unit's: threads and priorities on one processor, locks, sleeps, sockets, files
and the clock, asked of an old kernel. It is run by hand, since it needs qemu-system-arm and Debian's old kernel (its
README.md says how). Here its programs are built as its tests.txt says, each in its kind, its own two with all warnings
as errors, and each must have the words by which it says that it passed: so the list cannot fall behind the tests.
FINDINGS Addendum 101.

### oldkernel.archive

tools/oldkernel/initramfs.py writes the programs, their data, and BusyBox and the C library out of Gemini's own firmware
into one archive, as the emulated machine starts from it. That it starts is for the run by hand.

### oldkernel.judge

tools/oldkernel/judge.py asks the machine's log for one PASS of each run on the list, and for its end. It does not rest
on the failures: a failing program whose last line has no end took the line with its FAIL into that one, and the run
counted as passed (the second look at release A64's gate). Here it judges logs made from the list, right and spoiled in
ten ways.

## release A64, three fixes on the screens (FINDINGS Addendum 104; DECISIONS W69)

release A64, three fixes on the screens (FINDINGS Addendum 104; DECISIONS W69): their checks stand after the others, so
that the line numbers cited above stay valid. Every name in them is made up

### letters.host

letters.host: names in 34 languages, whole and broken, from the export to the screen and to their place in the lists;
and the deck of a track without an analysis

### letters.san

letters.san: the same under ASan+UBSan: no byte is read past a name's end

### letters.x32

letters.x32: the same as 32-bit code

### letters.arm

letters.arm: the same as compiled for the unit, under qemu-arm

### letters.screens

letters.screens: the eleven screens of these fixes drawn by the player under ASan+UBSan: the approved ones, and what can
be read on them is what the player knew

### odd_tracks.host

odd_tracks.host: tracks that are not the usual ones, picked in the whole player: paths of up to 3,600 bytes in Latin,
Russian, Greek and Japanese letters load with their analysis, from the own stick and over LINK, and are found again when
the stick was out; what the screen says of an analysis that is there in part, and of a BPM at -100 %

### odd_tracks.san

odd_tracks.san: the same under ASan+UBSan

### odd_tracks.x32

odd_tracks.x32: the same from the 32-bit player

### odd_tracks.arm

odd_tracks.arm: the same from the ARMv5 player that goes into the images, under qemu-arm

### letters.cost_sort

letters.cost_sort: names with accents, Greek and Cyrillic do not make the sort expensive: 4,000 of them (tests/bigpdb.py
--letters) within the limit that holds for ASCII

### letters.cost_frame

letters.cost_frame: nor the browser's frame that shows them

### letters.cost_broken

letters.cost_broken: nor do names that are no text: 500 titles of 95 bytes that never begin a letter, 90 of them the
same (tests/bigpdb.py --broken); each comparison went back to the start before, and these took 456 M

## release A64, the deck (FINDINGS Addendum 105)

release A64, the deck (FINDINGS Addendum 105): its legs added here, after the sync's, so that the line numbers cited
above stay valid. Their sticks are made up (tests/screens_stick.py)

### transport.loops

transport.loops: a loop set by its button runs from wherever in the beat it is pressed, in phase and without a click:
every size at every sixteenth of a beat, at four tempos, with the fader up and down, a 48 kHz track, SLIP, REV and
KEYLOCK, halved as it runs, kept as a hot loop; without a beat grid the beats are the library's; KEYLOCK at the bottom
of the 100 % range stands still; LOOP OUT gives a loop that is music, and in time: at every QUANTIZE BEAT VALUE, from an
in-point anywhere beside its beat, and without QUANTIZE; no loop shorter than a CDJ's shortest, 294 frames at 44.1 kHz:
a loop of the stick, one halved and doubled, and 20,000 random presses (FINDINGS Addendum 105 §2, §3, §5, §11;
tests/transport_test.c [9] to [12], the host's run above; its ASan+UBSan, 32-bit and ARMv5 runs pass it whole)

### deck_check.host

deck_check.host: the deck as the DJ meets it, on the screen, the lights and the stick: My Settings taken once, by their
content, whatever the unit's dates say; browse_sort; the loops of a track without an analysis; 1/8 beat at every
sixteenth; LOOP OUT just after its in-point; a memory cue's name beside ZOOM; the bottom of the 100 % range; and what
Sander decided (DECISIONS Q299 to Q305): the lights of PLAY and CUE, folders of playlists, MASTER TEMPO on the screen,
WAVE's message, hot cues A to D with every track, SHIFT + CUE, and TRACK SEARCH and CONTINUE past the tracks that cannot
be played (tests/deck_check.py; FINDINGS Addendum 105); since release A65 what waits for the beat with QUANTIZE on, by
the MDJ-900's own buttons: a hot cue, RELOOP, SLIP and a halved loop, the keys pressed meanwhile, the beats we send to
other players, and what the lights and the screen show (DECISIONS Q309, Q310); LOOP ROLL, which leaves the CUE point
where it was; and at the track's end (FINDINGS Addendum 107 §3g) SLIP's two marks in the small waveform, its light and
its word, the end of the track left of the needle, and what the screen calls a loop that was cut there; the lights and
the word END of a deck that has played its track through, CUE and SEARCH there, and with CONTINUE a next track that
cannot be played, or one that follows a slip (§3h)

### deck_check.san

deck_check.san: the same under ASan+UBSan

### deck_check.x32

deck_check.x32: the same from the 32-bit player

### deck_check.arm

deck_check.arm: the same from the ARMv5 player that goes into the images, under qemu-arm

### deck_check.tsan

deck_check.tsan: the same under ThreadSanitizer, race-free with NO suppression: a load's thread hands the deck the
library's BPM

### walk.host

walk.host: TRACK SEARCH and CONTINUE past the tracks that cannot be played, on the player's own threads (DECISIONS Q305;
FINDINGS Addendum 105 §8g; tests/walk_test.c): one looked at in a pass of the main loop, the old track playing, the keys
waiting for the track that is found; LOADING and the lights without a flicker; a pick from the browser, a pulled stick,
the other player gone, a stick that reads or opens nothing, no memory: over at once; the other player MASTER meanwhile,
and the track that is found on its beat; the buttons while a sample rate is read over LINK, a pick from the other
player's list, the browser opened meanwhile (§11)

### walk.san

walk.san: the same under ASan+UBSan

### walk.x32

walk.x32: the same as a 32-bit program

### walk.arm

walk.arm: the same as compiled for the unit, under qemu-arm

### walk.tsan

walk.tsan: the same under ThreadSanitizer, race-free with NO suppression

### jumpwait.$k

jumpwait.$k: with QUANTIZE on, a hot cue, RELOOP and BEAT JUMP wait until the music stands in its beat where their
target stands in its own, SLIP's way back from a hot cue for the next beat, and a loop halved behind the playhead, or
made shorter by an AUTO LOOP button, plays its beat out, as on a CDJ-2000NXS2 (DECISIONS Q309, Q310; FINDINGS Addendum
107 §3, §6; tests/jumpwait_test.c): the sound against a deck without the press and a fresh one at the target, bit for
bit but for the edge, at 80, 126 and 174 BPM, every QUANTIZE BEAT VALUE, +8 and -8 %, with MASTER TEMPO, at sixteen
places in the beat; a press just after its moment; RELOOP on a paused deck in both jog modes; the keys that do nothing
while one waits, the loop keys among them, what ends it and what does not; a hot cue out of a loop, of 1/8 beat to 4, at
the turn of the loop if that is sooner, also a cue some ms before its beat or after it; a hand on the platter; the edge
whole while the fader, the jog or PITCH BEND moves; SLIP, with one finger and two, tapped, a hot loop as a plain cue,
begun while VINYL's start spins up, and with a hand on the platter in front of the track, which that does not touch, nor
does another slip just before it, nor SLIP PAUSE's brake, nor a loop or a hot cue that is let go under the hand; a
loop's last millisecond; the track's end; an AUTO LOOP button in a running loop, shorter and longer, and with QUANTIZE
off, at once; the decoder's window: the sound ready from the target's first frame, below the window too, SLIP's own
kept, and not there in time a beat later instead of into silence, out of a loop by that loop's turns; 24,000 random
keys, judged by what the stretcher really plays; and the place that is said to be heard, on which it all rests, against
that too, also in the tenth of a second after REV, SEARCH and VINYL's start, and a hot cue pressed then

### jumprace.$k

jumprace.$k: hot cues and RELOOP pressed on the panel while the deck plays, on the player's own 1 ms reader, its own
audio thread and its main loop at once (tests/jumprace_test.c): read back from the sound, the beat runs on through every
jump; the queued sound stays with audio_rewind on, the output clock has the beat at its time, through SLIP's way back
and BEAT JUMP too, and the status for other players and the screen say of a RELOOP that waits that its loop runs. Under
ThreadSanitizer: race-free with NO suppression

### deckplay.$k

deckplay.$k: the deck's random play, $k (release A65, FINDINGS Addendum 108; tests/deckplay_test.c): all its keys, the
hand on the platter, and what the main loop, BEAT SYNC and a pulled stick do to it, in any order and at any moment, on
tracks of every kind: of some seconds or a few frames, with a beat grid, without one or with a damaged one, from memory
or through a window that fills slowly. After every action and every block of sound the deck must keep the rules of
tests/deck_rules.h: what a deck that plays may be in, and what one that has stopped may still hold; one that stands does
not start by itself, and is silent; the deck, the CUE point and a loop lie in the track, and in a loop it does not end.
And the record that this play makes must have every field of the deck that is ever used (tests/deck_fields.h). What no
rule says it does not see: whether a key does the right thing is asked by the tests with a script

### deckplay.same

deckplay.same: all that the deck knows, answers and gives out in the random play comes out the same on this computer, under
the sanitizers, as 32-bit code and as compiled for the unit: one number for everything (deckplay.$k's last line). So nothing
in the deck hangs on the width of a number, on the order in which a compiler works, or on a place in memory

### deck_beside.self

The instrument for a change of the deck's code that is to change nothing is tried (tests/deck_beside.py): it plays the
random play on two versions of the deck and says, by its name, the first thing that is not the same. The deck beside itself
is the same, and of the planted faults of the two lists that sit in the deck's own files some of each kind are noticed,
each by its place in the record: a field, an answer, the sound, what the window is told.

What such a change shows with it, it shows by hand: a million actions in all four builds, and with `--faults` all the planted
faults, with `--without` each statement of a function gone by itself. FINDINGS Addendum 108.

### deck_faults.self

deck_faults.self: the deck's tests, tested (tests/deck_faults.py, tests/testdata/deck_faults.txt: each one part of a fix
taken out): all 412 still have their place in the source, and here one of each kind is planted, and caught by its test

### flac.$k

flac.$k: a FLAC that is damaged, or goes on with another file's bytes, plays what is left of it, each frame in its
place, silence for what is missing, and ends nothing: made-up ones of seventeen shapes, whole and damaged in every way
there is, in two places too, played, jumped about in, the reader alone and the player whole; the next pick does not wait
for a search in one (tests/flac_test.c)

### flac.tsan

flac.tsan: the same player's part race-free: the decoder's thread in the middle of a search, and the main loop that ends
it

### checks.ended

checks.ended: the checks tested: run64 takes a test that passed, and refuses one that leaks, one that races and says so
in a log of its own, one that ends with another number than 0, one with a check too few and one that failed, each for
its reason (tests/ended.c)

## release A65, what a stick carries on (FINDINGS Addendum 108)

### settings.$k

the settings' file on a stick, $k (tests/settings_test.c; src/dj/mdj_settings.h, whose table gives each setting's name,
place, first value and limits): files that release A64's own reader and writer made (tests/testdata/settings/) are read, and
written again byte for byte: what a stick gets that had none; one with each of the 40 settings changed, so that every one of
them is read into its own field; and 25 numbers for each setting, which become what they became on A64 (limits.txt, a table). The limits hold for
--audio's two numbers as well, and each number of mdj_settings_t has one row in the table. What is unclear about cue_write,
and files that are no text: cues.host

## release A65, one pass of the main loop (FINDINGS Addendum 108)

### pass.$k

pass.$k: a pass of the main loop does what is due, and nothing else, and then rests for 2 ms. All that the player does
outside its threads hangs on it. Until release A65 only the unit ran it, and the gate read it as text; the simulator had
a loop of its own. tests/pass_test.c runs app_unit_pass, with the player's own functions behind it and stand-ins for
what the unit has around the player: a clock that moves only while the pass rests, /dev/keyb, the panel, the jog's
display, a stick, /tmp and the log. Each case is one that a single line of the pass brings about:

- the keys: one record a pass, read from the device only where no 1 ms reader runs, and acted on in that pass; what the
  reader leaves for the main loop, done with the next one; the decoder told at once that the deck plays backwards;
- the screen: a frame every 42 ms, every 34 with the panel's refresh measured, however long a frame takes to draw, and
  the panel gets what was drawn; the lights with every fourth; the refresh measured again in the moment of a flip, while
  the deck stands or is empty; the per-frame record;
- the stick, each second: found, mounted again, gone; no second mount while nobody can say whether the first is there; one
  without a library looked at again and again. The deck plays on without its stick, and is paused when its sound has run
  out, but not with a track of the other player's. The log cut at 1 MB, and the heartbeat's file;
- the four flag files ten times a second, the lines of each minute, the jog's display every 42 ms;
- a changed setting written after 2 s, a cue point after 1.5; a longer buffer after an underrun; NO SOUND on the screen
  for as long as that lasts; the audio thread's lines printed for it; a decoder that has to hurry raised at once;
- the deck lock free wherever the pass waits, for the audio thread wants it every 2.9 ms.

One case is not about the pass, but about the judge of soak.real: the simulator's self-check. It holds each block that
the deck plays plainly against the track, sample for sample. A hot cue held in SLIP is over by itself in the middle of
such a block: up to the cue's edge the block is compared, to the frame, and no further.

What it does not see: how long a pass takes on the unit, for this clock stands still while the player works. So it does
not notice either when a thing is done twice in a row and the second time changes nothing (a frame drawn twice). That main
makes these passes at all, and how it begins and ends, is for `ways.$k`.

### ways.$k

ways.$k: the player's real main, from its start through its loop and out again. The unit's way back to the stock app
hangs on that: mdj_checker.sh goes by the player's exit code and by its note (docs/SAFETY.md B3, D2), and until release
A65 no test had the real main come to its loop. tests/ways_test.py starts the program itself, linked with a pretend unit
that has the C library's names (tests/ways_unit.c), and lets things happen to that unit meanwhile. There are 29 ways:

- **to the stock app, with 42 and a note that says why:** SHIFT and EJECT held for more than 3 s, and the last thing
  on the panel is that the stock app comes; the same where the 1 ms reader could not start, and with the panel
  driver's buffer in use. MDJ_STOCK on the stick as the player starts; the same where /dev/keyb is busy, without fb0,
  with that buffer there, and where the note cannot be written (then 42 alone). A stick with MDJ_STOCK.TXT that is put
  in later, in another one's place or as the first;
- **to the next candidate, with 43:** no /dev/keyb; no fb0; no sound card; one that takes no format; the audio thread
  refused; MDJ_DIAG on the stick without a sound card, which is answered first;
- **a stop, with 0:** SIGTERM; SIGINT; where the checker takes the heartbeat's file away again and again: it comes
  back every second, and on the way out before the stick is seen to and behind that; after SHIFT and EJECT were let go too early; where
  memory cannot be locked; where the run before has left its mount behind, which is let go first; with the panel
  driver's buffer in use, which leaves fb0 on show; after the stick was pulled, also with something to save: nothing is
  tried then;
- **with something to save:** a setting and two hot cues changed just before a stop, and before the hatch: all of it
  is on the stick, a thread of its own has written it, and the main loop nothing; and a track whose old cue lists the player is to put right (DECISIONS W74), just before a stop: its
  files stay as they are, for its next load does that;
- **the checker tries the player,** `--ping`: it says the words that mdj_checker.sh compares, and touches nothing.

Each time but the last the heartbeat's file is there before a device or the stick is touched, and gone at the end; the
outputs are muted before the stick is touched, and again on the way out, behind the note, for what comes then could
hang; the stick is mounted read-only, is so again behind each write, and is let go; nothing is written but on the stick,
in /tmp and on the devices; the memory is locked before the first pass; and a start that hands the unit back leaves the
panel as it was.

Nothing real is touched. The program can open only what lies in the run's folder; the test looks what it has open while
it runs; and before the first run it looks that the player asks the C library for nothing else that could reach a device
(`--asks`; what it asks for beside the pretend unit stands there with the reason).

What it does not see: the pretend unit answers as we think that the unit does, and says yes to every ioctl. What its
drivers do with them, only a unit shows.

### savejob.$k

savejob.$k: what goes to the stick, the cue points and the settings, is written by a job (src/dj/app_save.h), and nothing
else of the player waits for it. Until release A65 the main loop wrote it: on Sander's units it stood still for 1.0 to 2.5
s with each hot cue, and with it the screen, the lights, the browser and all that the other player hears of this one
(FINDINGS Addendum 111). tests/savejob_test.c has the unit of `pass.$k` (tests/one_unit.h) with a stick on which an fsync
takes a third of a second, or a whole one; a save has ten. By that unit's clock a job's thread works in no time and waits
for the stick, so a run repeats itself.

- **One save,** a second for each fsync: 5,000 passes of the main loop meanwhile, each of 2 ms, a frame every 42 ms, the
  heartbeat every second, and nothing that the main loop itself reads from the stick or writes there. The job at the
  decoder's ordinary level. The log says how long it took, and how long the main loop was held for it.
- **At each of its ten steps** something happens: another cue; another track; both; the same track again, with and without
  another cue; three tracks one behind the other, each with a cue; a setting; the stick pulled and put in again, soon and
  late; Gemini's supervisor unmounting it, after which the kernel does not mount it again until it is put in anew. Behind it
  every cue is in the files, which are byte for byte those of a save without any trouble; nobody has mounted or unmounted anything under the job, and the stick is read-only.
- **Pulled at each step, and another stick put in** that has files of the same names: not a byte of it is changed; on the
  first one each file is the old one or the new one; and the screen says that the cue is not saved. The same if the track
  has left the deck already.
- **What the DJ sees:** the next track is there at once, and a third one waits, with the reason on the screen, if there
  is no place for the second one's changes any more; the same track waits for its own cue points; a file that is not
  there; the browser's covers wait.
- **The player's end** before and at each step, with another cue and a setting still to be written: all of it is on the
  stick when the player leaves, and that is read-only. From a stick that does not answer it leaves after 30 s, with a
  heartbeat each second.
- **A stick that makes trouble:** a replaced file that is open somewhere, so that the kernel does not make the stick
  read-only: for a second, and for 40; an fsync that fails once, and for good; the kernel's lock on a damaged FAT; a
  write-protected one; no thread to be had, so that the main loop does it; no answer for 20 s, which the screen says.
- **Several things at a time:** a save that is made again while another track's waits behind it; all writes failing for a
  moment as two tracks' cues are to be saved, which counts as one failed try for each; old lists that cannot be put right
  while the DJ sets a cue; the stick's mount gone between a load's reads of the two files, so that no cue may go into one of
  them alone.
- **The words for it:** the stick pulled, and the next track picked before the player has looked for it; a cue that waits
  behind a save that itself has nothing to say. `NOT SAVED` stands for 2 s, whatever comes, and what comes waits behind it.
- **At the track's end** (FINDINGS Addendum 107 §3g, §3h): the track is over while its cue is being saved, and the deck
  stands at its end, and says so to other players; with CONTINUE the next one plays at once, and two cues of the one before
  are still written. A loop that is cut at the track's end and stored on a hot cue's button ends in the track in both files.
- **When it begins:** not while the decoder hurries, but after 12 s all the same. Old cue lists that are put right
  (DECISIONS W74) go this way too, and without a word on the screen.
- **20 sessions at random** of 60 such things each, at any pass, writes that fail and the kernel's lock among them: no cue is
  lost without a word on the screen, and no file is harmed. `savejob_test WORK lives N` makes as many as one likes.

What it does not see: how long a real stick takes, and what the unit's one processor makes of four threads at a time. And
what a power cut in the middle of an fsync leaves on a stick is for §8's order of each replace.

### savesync.$k

savesync.$k: one of two players saves a hot cue onto a slow stick, for 10 s, while the other is in SYNC with it or is its
MASTER (tests/savesync_test.c, on the two units of tests/two_units.h). A status still comes at least every 0.26 s, each
beat of the music still has its packet, and the follower's beats stay within 3 ms of the MASTER's. And, so that this test
is known to see it: where no thread can be started, and the main loop writes the cue itself as it did until release A65,
no status comes for 10 s, and half of the beats are never sent. After 3 s without one our player takes another for gone.

### savejob.tsan

savejob.tsan: both of these under ThreadSanitizer. What the tests themselves pass between the threads are single words
that order nothing, so that it sees the player's own hand-over alone: the copy of what is to be written, and what became
of it.

### pass_faults.self

pass_faults.self: the tests of the player's real main, tested (tests/pass_faults.py, tests/testdata/pass_faults.txt: a
line of the pass, of the start, of the end or of a save taken out by itself, or changed): all 151 still have their place in
the source, and here a few are planted, and caught by `pass.$k`'s test, by `ways.$k`'s and by `savejob.$k`'s

## 10. docs

### docs.player_files

Every file of the player, in whatever folder of src/, boot/, onbox/, tests/, bench/ and gen/ it lies, is on player/README.md with a
line, and the line is what the file says of itself at its beginning: player/gen/mkreadme.py makes that list, and with --check it
says where the page is another one. gate.self tries it: a new file, one in a new folder, one that moved, one that says something
else now, one that says nothing. (Until release A65 the lines were written by hand, and a file in a folder of src/ would have been
missed.)

When it fails: not in player/README.md: and the files; `cd player && python3 -I -B gen/mkreadme.py` writes the list anew.

### docs.tools

every firmware/ and tools/ script is listed in README.md

When it fails: not in README.md:$missing

### docs.current_release

The public front page says which release is the current one, and the guide how much room it left; both must name the
release that docs/RELEASES.md has as CLEARED for the add-on. The front page named release A60 for two releases in a row
(the quality review, its finding 9). In the main tree the front page is that of maint/github/overlay/, in the public copy
README.md; the guide is docs/DEVELOPING.md in both. In the main tree STATUS.md must name that release too, once. The
manual for DJs, docs/MANUAL.md, says in its second line which release it describes: with a new release the check fails until
somebody has gone through it.

### docs.record

Every addendum has its file in docs/record/ ("FINDINGS Addendum 76" is docs/record/A076.md), which begins with its own
heading and has a text below it, and its line in docs/FINDINGS.md: its date, what it is about, what became of it. A line
leads to its own addendum, the numbers stand in their order and each once, and a number without a file is told in a
paragraph of its own, with where it is. So nobody has to read the record through to find what it holds.

Beside the addenda stand what came before the first of them (three files) and how four working documents came about; one
that is missing or empty fails. Anything else in that folder fails too: all of it goes into the public copy but private/,
which the main tree alone has, so a private text one folder too high would be published. Release A65, FINDINGS Addendum
108; DECISIONS W65.

What it does not see: whether a line says the right thing, and a private text under one of those names. That the parts put
together are the bytes of the three files that the record was until release A65 is shown by hand: `maint/record.py check
--as COMMIT`.

### docs.manual

What docs/MANUAL.md does not write by hand is right. tools/manual/buttons.py asks the player's own keymap
(player/src/common/mdj_keymap.h, in a small program) what each of the 30 measured buttons of an MDJ-900 is, with and without
SHIFT, and docs/buttons.md must be the page it makes of that. tools/manual/pictures.py makes the five pictures again from the
picture book (player/tests/screens/), refuses a screen that is not the approved one, and compares them pixel for pixel with
docs/images/manual/; the manual must show these five and no other. So a button that moves, a new key and a screen that is
approved anew each say here that the manual has to follow. Release A65, FINDINGS Addendum 108 §2.

What it does not see: whether the words are true. What a plain button does while SHIFT is held and the controls that are no
keys are words in buttons.py, and all of MANUAL.md but its pictures is read by nobody. The pictures want the Pillow that
setup.sh installs: another version may draw the numbers around the deck otherwise.

### hook.self

maint/hooks/pre-commit, which git runs before a commit once `git config core.hooksPath maint/hooks` has switched it on,
tried on a copy of this tree made a repository of its own. A commit with a wrong image hash in STATUS.md, with an
addendum that the index does not have, or with both, is refused, and what is wrong in the work tree but not about to be
committed is no matter. A title, an artist, an album, a playlist, a file's name and the library's size in a new line, a
title over a line's end, in a file's own name and in a file that is no text are refused by file, line and kind, and the
hook never says the name, nor lets the record's checker say it, which tells a file by its name; one that stood there
before is no matter. C of the player or of its tests that is not laid out as tools/format.sh does it is refused by file
and line; what the commit does not touch is no matter, unless it changes the rules of the layout: then every file is
asked. The commit of a merge is looked at in the same way (maint/hooks/pre-merge-commit). Without the export, or with
another, or without clang-format 22.1.8, the hook says so and lets the commit pass; when the reader of the names is
broken it does not. Where that formatter is not, the cases that need it are left out and the last line says so: the
check pins the number of cases for both. The names are taken from the export at run time and stand only in the copy,
inside the run's folder. The public copy has no such hook; there the check says so and passes. Release A65, FINDINGS
Addendum 108 §2 and §4; DECISIONS W65.

What it does not see: whether the hook is switched on, and what is committed with --no-verify. The hook itself does not see a
commit's message, nor what git asks no such hook for: a cherry-pick or a revert (but where a conflict was settled by hand), a
rebase, git am, and a merge that only moves the branch on. A new `clang-format off` is no matter to it: source.format counts
those lines.

### private.outside

At the end of a run: no file that came into /tmp or /var/tmp since its beginning names anything of the owner's library,
whoever wrote it, and whatever time it says it is of. Every program that asks for the temporary folder is given one
inside the run's work folder, so nothing should be there at all. It fails too when another program on the machine left
such a file meanwhile: that is a leftover to delete, whoever made it. A file that goes by itself within half a minute
was not left (the text that another user's compiler has there for a moment); the last line counts it. The folders are
read again when it has gone, since another file may stand in its place.

DECISIONS Q85, W66; a reader of the export once left the owner's track list in /tmp (release A63).

### tree.unchanged

the run left the tree as it found it (no file, directory or link added, changed or removed outside logs/ and .git/)

When it fails: the run changed the tree:

### vm_check.at_end
(l.1058 until release A63)

at the end as at the start (DECISIONS Q165): where the gate VM's lock is installed this run still holds it (the check
never takes it: a lock let go during the run is not held now), the CDJ emulator's entry scripts still carry the patch
line, and no process of the emulator or its build runs (tools/vm_quiet_check.py again)

## Old numbers

Until release A63 a check was called by the line it stood on. This table gives the name behind a number that an
addendum, a report or a comment cites, by the release whose verify.sh it counts in (a test player's numbers are those of
the release after it; a dash: that release did not have the check). The numbers of release A62 and before moved whenever
a line was added above them.

| name | A58 | A59 | A60 | A61 | A62 | A63 |
|---|---|---|---|---|---|---|
| `stock.image` | l.57 | l.73 | l.73 | l.73 | l.73 | l.73 |
| `vm_check.self` | - | l.80 | l.80 | l.80 | l.80 | l.80 |
| `vm_check.refuses` | - | l.81 | l.81 | l.81 | l.81 | l.81 |
| `gate_vm.tools` | - | l.82 | l.82 | l.82 | l.82 | l.82 |
| `gate_vm.installed` | - | l.83 | l.83 | l.83 | l.83 | l.83 |
| `tools.zig` | l.59 | l.84 | l.84 | l.84 | l.84 | l.84 |
| `stock.unpack` | l.60 | l.85 | l.85 | l.85 | l.85 | l.85 |
| `stock.busybox` | l.63 | l.88 | l.88 | l.88 | l.88 | l.88 |
| `tools.qemu` | l.65 | l.90 | l.90 | l.90 | l.90 | l.90 |
| `brick.audit` | l.68 | l.93 | l.93 | l.93 | l.93 | l.93 |
| `brick.self` | l.69 | l.94 | l.94 | l.94 | l.94 | l.94 |
| `brick.flash_tools` | l.70 | l.95 | l.95 | l.95 | l.95 | l.95 |
| `logger.rules` | l.71 | l.96 | l.96 | l.96 | l.96 | l.96 |
| `logger.rules_self` | l.73 | l.98 | l.98 | l.98 | l.98 | l.98 |
| `addon.rules` | l.75 | l.100 | l.100 | l.100 | l.100 | l.100 |
| `addon.rules_self` | l.76 | l.101 | l.101 | l.101 | l.101 | l.101 |
| `onbox.build` | l.81 | l.106 | l.106 | l.106 | l.106 | l.106 |
| `onbox.static` | l.82 | l.107 | l.107 | l.107 | l.107 | l.107 |
| `onbox.again` | l.83 | l.108 | l.108 | l.108 | l.108 | l.108 |
| `${t%_test}.build_arm` | l.85 | l.110 | l.110 | l.110 | l.110 | l.110 |
| `stream.build_arm` | l.87 | l.112 | l.112 | l.112 | l.112 | l.112 |
| `rq_table.build_arm` | l.88 | l.113 | l.113 | l.113 | l.113 | l.113 |
| `crc_table.build_arm` | - | l.114 | l.114 | l.114 | l.114 | l.114 |
| `sb.self` | l.92 | l.118 | l.118 | l.118 | l.118 | l.118 |
| `image.tooling` | l.93 | l.119 | l.119 | l.119 | l.119 | l.119 |
| `image.v2` | l.94 | l.120 | l.120 | l.120 | l.120 | l.120 |
| `image.v2_pinned` | l.95 | l.121 | l.121 | l.121 | l.121 | l.121 |
| `image.player_test` | l.96 | l.122 | l.122 | l.122 | l.122 | l.122 |
| `image.player_refuses` | l.98 | l.124 | l.124 | l.124 | l.124 | l.124 |
| `image.no_overwrite` | l.99 | l.125 | l.125 | l.125 | l.125 | l.125 |
| `image.addon` | l.100 | l.126 | l.126 | l.126 | l.126 | l.126 |
| `image.addon_pinned` | l.102 | l.128 | l.128 | l.128 | l.128 | l.128 |
| `image.addon_refuses` | l.103 | l.129 | l.129 | l.129 | l.129 | l.129 |
| `image.own_members` | l.107 | l.133 | l.133 | l.133 | l.133 | l.133 |
| `image.fresh_members` | l.108 | l.134 | l.134 | l.134 | l.134 | l.134 |
| `image.rom_rules` | l.109 | l.135 | l.135 | l.135 | l.135 | l.135 |
| `image.independent` | l.110 | l.136 | l.136 | l.136 | l.136 | l.136 |
| `image.updater` | l.111 | l.137 | l.137 | l.137 | l.137 | l.137 |
| `report.check` | l.113 | l.139 | l.139 | l.139 | l.139 | l.139 |
| `logger.members` | l.117 | l.143 | l.143 | l.143 | l.143 | l.143 |
| `logger.box` | l.118 | l.144 | l.144 | l.144 | l.144 | l.144 |
| `addon.members` | l.119 | l.145 | l.145 | l.145 | l.145 | l.145 |
| `addon.box` | l.120 | l.146 | l.146 | l.146 | l.146 | l.146 |
| `deck.build` | l.125 | l.151 | l.151 | l.151 | l.151 | l.151 |
| `deck.host` | l.126 | l.152 | l.152 | l.152 | l.152 | l.152 |
| `deck.tempo_rates` | l.128 | l.154 | l.154 | l.154 | l.154 | l.154 |
| `deck.slip_returns` | l.129 | l.155 | l.155 | l.155 | l.155 | l.155 |
| `deck.stretcher_out` | - | l.156 | l.156 | l.156 | l.156 | l.156 |
| `source.thread_starts` | l.130 | l.157 | l.157 | l.157 | l.157 | l.157 |
| "source.audio_no_alloc": `clang.audio_thread` and `reach.threads` have it since release A65 | l.131 | l.158 | l.158 | l.158 | l.158 | l.158 |
| `scratch.build` | l.132 | l.159 | l.159 | l.159 | l.159 | l.159 |
| `scratch.host` | l.133 | l.160 | l.160 | l.160 | l.160 | l.160 |
| `sync.host` | l.135 | l.162 | l.162 | l.162 | l.162 | l.162 |
| `link.host` | l.136 | l.163 | l.163 | l.163 | l.163 | l.163 |
| `link.peer_tool` | l.137 | l.164 | l.164 | l.164 | l.164 | l.164 |
| `sync_link.asan` | l.138 | l.165 | l.165 | l.165 | l.165 | l.165 |
| `prolink.host` | l.139 | l.166 | l.166 | l.166 | l.166 | l.166 |
| `prolink.peer_tool` | l.140 | l.167 | l.167 | l.167 | l.167 | l.167 |
| `plnet.host` | l.141 | l.168 | l.168 | l.168 | l.168 | l.168 |
| `beatclaim.host` | l.142 | l.169 | l.169 | l.169 | l.169 | l.169 |
| `beatwait.host` | - | l.170 | l.170 | l.170 | l.170 | l.170 |
| `beatwait.asan` | - | l.171 | l.171 | l.171 | l.171 | l.171 |
| `decprio.host` | - | l.172 | l.172 | l.172 | l.172 | l.172 |
| `decprio.asan` | - | l.173 | l.173 | l.173 | l.173 | l.173 |
| `rotary.host` | - | l.174 | l.174 | l.174 | l.174 | l.174 |
| `rotary.asan` | - | l.175 | l.175 | l.175 | l.175 | l.175 |
| `transport.host` | - | l.176 | l.176 | l.176 | l.176 | l.176 |
| `transport.asan` | - | l.177 | l.177 | l.177 | l.177 | l.177 |
| `transport.autoloop` | - | l.178 | l.178 | l.178 | l.178 | l.178 |
| `transport.jog_paused` | - | l.179 | l.179 | l.179 | l.179 | l.179 |
| `transport.slip_pause` | - | l.180 | l.180 | l.180 | l.180 | l.180 |
| `transport.slip_set_paused` | - | l.181 | l.181 | l.181 | l.181 | l.181 |
| `transport.search_tap` | - | l.182 | l.182 | l.182 | l.182 | l.182 |
| `syscall_audit.table` | - | l.183 | l.183 | l.183 | l.183 | l.183 |
| `prolink_interop.self` | l.143 | l.184 | l.184 | l.184 | l.184 | l.184 |
| `replace_order.self` | l.144 | l.185 | l.185 | l.185 | l.185 | l.185 |
| `syscall_audit.self` | l.145 | l.186 | l.186 | l.186 | l.186 | l.186 |
| `stall_check.self` | l.146 | l.187 | l.187 | l.187 | l.187 | l.187 |
| `outclock.host` | l.147 | l.188 | l.188 | l.188 | l.188 | l.188 |
| `lib.host` | l.148 | l.189 | l.189 | l.189 | l.189 | l.189 |
| `keylock.build` | l.149 | l.190 | l.190 | l.190 | l.190 | l.190 |
| `keylock.splice` | - | l.191 | l.191 | l.191 | l.191 | l.191 |
| `keylock.host` | l.150 | l.192 | l.192 | l.192 | l.192 | l.192 |
| `keylock.asan` | - | l.193 | l.193 | l.193 | l.193 | l.193 |
| `bigfont.host` | - | l.194 | l.194 | l.194 | l.194 | l.194 |
| `ui.build` | l.151 | l.195 | l.195 | l.195 | l.195 | l.195 |
| `ui.host` | l.152 | l.196 | l.196 | l.196 | l.196 | l.196 |
| `ui.memory_cues` | l.153 | l.197 | l.197 | l.197 | l.197 | l.197 |
| `onbox.compile` | l.154 | l.198 | l.198 | l.198 | l.198 | l.198 |
| `input_tool.host` | l.155 | l.199 | l.199 | l.199 | l.199 | l.199 |
| `output_tool.no_paths` | l.156 | l.200 | l.200 | l.200 | l.200 | l.200 |
| `ledproto.host` | l.157 | l.201 | l.201 | l.201 | l.201 | l.201 |
| `ledproto.asan` | l.158 | l.202 | l.202 | l.202 | l.202 | l.202 |
| `audio_safety.host` | l.159 | l.203 | l.203 | l.203 | l.203 | l.203 |
| `display_safety.host` | l.160 | l.204 | l.204 | l.204 | l.204 | l.204 |
| `ladder.host` | l.161 | l.205 | l.205 | l.205 | l.205 | l.205 |
| `cues.host` | l.162 | l.206 | l.206 | l.206 | l.206 | l.206 |
| `jog.host` | l.163 | l.207 | l.207 | l.207 | l.207 | l.207 |
| `resample.host` | l.164 | l.208 | l.208 | l.208 | l.208 | l.208 |
| `resample.antialias` | l.165 | l.209 | l.209 | l.209 | l.209 | l.209 |
| `sinc_table.regenerates` | l.166 | l.210 | l.210 | l.210 | l.210 | l.210 |
| `sinc_table.half_regenerates` | - | l.211 | l.211 | l.211 | l.211 | l.211 |
| `sinc_table.host` | - | l.212 | l.212 | l.212 | l.212 | l.212 |
| `art.host` | l.167 | l.213 | l.213 | l.213 | l.213 | l.213 |
| `art.fuzz` | l.168 | l.214 | l.214 | l.214 | l.214 | l.214 |
| `ui.artwork` | l.170 | l.216 | l.216 | l.216 | l.216 | l.216 |
| `anlz_read.build` | l.172 | l.218 | l.218 | l.218 | l.218 | l.218 |
| `pdb_read.tracks` | l.173 | l.219 | l.219 | l.219 | l.219 | l.219 |
| `pdb_read.playlists` | l.174 | l.220 | l.220 | l.220 | l.220 | l.220 |
| `cues.pyrekordbox` | l.175 | l.221 | l.221 | l.221 | l.221 | l.221 |
| `parser.fuzz` | l.185 | l.231 | l.231 | l.231 | l.231 | l.231 |
| `src.fuzz` | l.186 | l.232 | l.232 | l.232 | l.232 | l.232 |
| `pcm_window.tsan` | l.187 | l.233 | l.233 | l.233 | l.233 | l.233 |
| `fonts.regenerate` | l.189 | l.235 | l.235 | l.235 | l.235 | l.235 |
| `checker.dry_run` | l.191 | l.237 | l.237 | l.237 | l.237 | l.237 |
| `link.tsan` | l.192 | l.238 | l.238 | l.238 | l.238 | l.238 |
| `plnet.tsan` | l.193 | l.239 | l.239 | l.239 | l.239 | l.239 |
| `beatclaim.tsan` | l.194 | l.240 | l.240 | l.240 | l.240 | l.240 |
| `probe.host` | l.195 | l.241 | l.241 | l.241 | l.241 | l.241 |
| `probe.one_cpu` | l.196 | l.242 | l.242 | l.242 | l.242 | l.242 |
| `netd.host` | l.197 | l.243 | l.243 | l.243 | l.243 | l.243 |
| `net_client.commands` | l.198 | l.244 | l.244 | l.244 | l.244 | l.244 |
| `net_client.host` | l.199 | l.245 | l.245 | l.245 | l.245 | l.245 |
| `checker.box` | l.200 | l.246 | l.246 | l.246 | l.246 | l.246 |
| `checker.soak` | l.201 | l.247 | l.247 | l.247 | l.247 | l.247 |
| `checker.dash` | l.202 | l.248 | l.248 | l.248 | l.248 | l.248 |
| `stream.host` | l.203 | l.249 | l.249 | l.249 | l.249 | l.249 |
| `rq_table.host` | l.204 | l.250 | l.250 | l.250 | l.250 | l.250 |
| `crc_table.host` | - | l.251 | l.251 | l.251 | l.251 | l.251 |
| `player.host` | l.206 | l.253 | l.253 | l.253 | l.253 | l.253 |
| `hatch.host` | l.207 | l.254 | l.254 | l.254 | l.254 | l.254 |
| `stick.host` | l.208 | l.255 | l.255 | l.255 | l.255 | l.255 |
| `player.hands_back` | l.209 | l.256 | l.256 | l.256 | l.256 | l.256 |
| `player.bank_tap` | l.210 | l.257 | l.257 | l.257 | l.257 | l.257 |
| `slip.sim` | l.211 | l.258 | l.258 | l.258 | l.258 | l.258 |
| `transport.sim` | - | l.259 | l.259 | l.259 | l.259 | l.259 |
| `transport.sim_all` | - | l.260 | l.260 | l.260 | l.260 | l.260 |
| `transport.sim_slip` | - | l.261 | l.261 | l.261 | l.261 | l.261 |
| `player.fails_fast` | l.212 | l.262 | l.262 | l.262 | l.262 | l.262 |
| `player.single_open` | l.213 | l.263 | l.263 | l.263 | l.263 | l.263 |
| `player.start_order` | l.214 | l.264 | l.264 | l.264 | l.264 | l.264 |
| `src.host` | l.215 | l.265 | l.265 | l.265 | l.265 | l.265 |
| `src.rate_cap` | l.216 | l.266 | l.266 | l.266 | l.266 | l.266 |
| `src.asan` | l.217 | l.267 | l.267 | l.267 | l.267 | l.267 |
| `player.session2` | l.218 | l.268 | l.268 | l.268 | l.268 | l.268 |
| `cuewrite.sim` | l.219 | l.269 | l.269 | l.269 | l.269 | l.269 |
| `cuewrite.partial_list` | l.220 | l.270 | l.270 | l.270 | l.270 | l.270 |
| `cuewrite.damaged` | l.221 | l.271 | l.271 | l.271 | l.271 | l.271 |
| `cuewrite.same_file` | l.222 | l.272 | l.272 | l.272 | l.272 | l.272 |
| `jog.sim` | l.223 | l.273 | l.273 | l.273 | l.273 | l.273 |
| `mdj500.sim` | l.224 | l.274 | l.274 | l.274 | l.274 | l.274 |
| `cues.asan` | l.225 | l.275 | l.275 | l.275 | l.275 | l.275 |
| `player.asan` | l.226 | l.276 | l.276 | l.276 | l.276 | l.276 |
| `mysetting.host` | l.227 | l.277 | l.277 | l.277 | l.277 | l.277 |
| `axis.real` | l.233 | l.283 | l.283 | l.283 | l.283 | l.283 |
| `mp3seek.real` | l.234 | l.284 | l.284 | l.284 | l.284 | l.284 |
| `stream.real` | l.235 | l.285 | l.285 | l.285 | l.285 | l.285 |
| `player.real` | l.236 | l.286 | l.286 | l.286 | l.286 | l.286 |
| `ui.three_band` | l.237 | l.287 | l.287 | l.287 | l.287 | l.287 |
| `cues.real` | l.238 | l.288 | l.288 | l.288 | l.288 | l.288 |
| `library.sim` | l.240 | l.290 | l.290 | l.290 | l.290 | l.290 |
| `library.no_playlists` | l.241 | l.291 | l.291 | l.291 | l.291 | l.291 |
| `settings.stick` | l.242 | l.292 | l.292 | l.292 | l.292 | l.292 |
| `bank.sim` | l.243 | l.293 | l.293 | l.293 | l.293 | l.293 |
| `mysettings.sim` | l.244 | l.294 | l.294 | l.294 | l.294 | l.294 |
| `beatsync.sim` | l.245 | l.295 | l.295 | l.295 | l.295 | l.295 |
| `beats.in_loops` | l.246 | l.296 | l.296 | l.296 | l.296 | l.296 |
| `beats.loop_pull` | - | l.297 | l.297 | l.297 | l.297 | l.297 |
| `beats.stalls` | l.247 | l.298 | l.298 | l.298 | l.298 | l.298 |
| `beats.stalls_say` | - | l.299 | l.299 | l.299 | l.299 | l.299 |
| `beats.stalls_loops` | l.248 | l.300 | l.300 | l.300 | l.300 | l.300 |
| `beats.stall_rate` | l.249 | l.301 | l.301 | l.301 | l.301 | l.301 |
| `beats.trim_3000` | l.250 | l.302 | l.302 | l.302 | l.302 | l.302 |
| `beats.trim_8000` | l.251 | l.303 | l.303 | l.303 | l.303 | l.303 |
| `beats.key_steps_3000` | l.252 | l.304 | l.304 | l.304 | l.304 | l.304 |
| `beats.key_steps_20000` | l.253 | l.305 | l.305 | l.305 | l.305 | l.305 |
| `beats.tempo_steps` | l.254 | l.306 | l.306 | l.306 | l.306 | l.306 |
| `beats.key_steps_mt_off` | l.255 | l.307 | l.307 | l.307 | l.307 | l.307 |
| `beats.seams` | l.256 | l.308 | l.308 | l.308 | l.308 | l.308 |
| `beatsync.trim_limit` | l.257 | l.309 | l.309 | l.309 | l.309 | l.309 |
| `beats.claim` | l.258 | l.310 | l.310 | l.310 | l.310 | l.310 |
| `beatsync.stalls` | l.259 | l.311 | l.311 | l.311 | l.311 | l.311 |
| `ladder.sim` | l.260 | l.312 | l.312 | l.312 | l.312 | l.312 |
| `keymap.sim` | l.261 | l.313 | l.313 | l.313 | l.313 | l.313 |
| `keymap.rotate` | - | l.314 | l.314 | l.314 | l.314 | l.314 |
| `mdj900.sim` | - | l.315 | l.315 | l.315 | l.315 | l.315 |
| `mdj900.first_unit` | - | l.316 | l.316 | l.316 | l.316 | l.316 |
| `mdj900.directions` | - | l.317 | l.317 | l.317 | l.317 | l.317 |
| `rotary.sim` | - | l.318 | l.318 | l.318 | l.318 | l.318 |
| `mdj900.asan` | - | l.319 | l.319 | l.319 | l.319 | l.319 |
| `transport.sim_asan` | - | l.320 | l.320 | l.320 | l.320 | l.320 |
| `transport.sim_slip_asan` | - | l.321 | l.321 | l.321 | l.321 | l.321 |
| `frames.sim` | - | l.322 | l.322 | l.322 | l.322 | l.322 |
| `leds.sim` | - | l.324 | l.324 | l.324 | l.324 | l.324 |
| `frames.asan` | - | l.325 | l.325 | l.325 | l.325 | l.325 |
| `link.sim` | l.262 | l.326 | l.326 | l.326 | l.326 | l.326 |
| `link.sim_asan` | l.263 | l.327 | l.327 | l.327 | l.327 | l.327 |
| `prolink.captures` | l.265 | l.329 | l.329 | l.329 | l.329 | l.329 |
| `prolink_net.host` | l.268 | l.332 | l.332 | l.332 | l.332 | l.332 |
| `prolink_net.waits` | - | l.334 | l.334 | l.334 | l.334 | l.334 |
| `prolink_net.tsan` | l.270 | l.335 | l.335 | l.335 | l.335 | l.335 |
| `twoaddr.host` | - | l.336 | l.336 | l.336 | l.336 | l.336 |
| `twoaddr.tsan` | - | l.337 | l.337 | l.337 | l.337 | l.337 |
| `autocue.levels` | l.272 | l.339 | l.339 | l.339 | l.339 | l.339 |
| `usb.sim` | l.273 | l.340 | l.340 | l.340 | l.340 | l.340 |
| `cuewrite.setting_off` | l.274 | l.341 | l.341 | l.341 | l.341 | l.341 |
| `cuewrite.pulled` | l.275 | l.342 | l.342 | l.342 | l.342 | l.342 |
| `cuewrite.readonly` | l.276 | l.343 | l.343 | l.343 | l.343 | l.343 |
| `cuewrite.readonly_forms` | l.277 | l.344 | l.344 | l.344 | l.344 | l.344 |
| `cuewrite.fails_safe` | l.278 | l.345 | l.345 | l.345 | l.345 | l.345 |
| `cuewrite.unreadable` | l.279 | l.346 | l.346 | l.346 | l.346 | l.346 |
| `cuewrite.not_ours` | l.280 | l.347 | l.347 | l.347 | l.347 | l.347 |
| `cuewrite.would_grow` | l.281 | l.348 | l.348 | l.348 | l.348 | l.348 |
| "cuewrite.no_memory": the check of a write-back needs no memory since release A64, which `limits.host` [8] holds since A65 | l.282 | l.349 | l.349 | l.349 | l.349 | l.349 |
| `cuewrite.no_folder` | l.283 | l.350 | l.350 | l.350 | l.350 | l.350 |
| `diag.no_folder` | l.284 | l.351 | l.351 | l.351 | l.351 | l.351 |
| `stickwrite.host` | l.285 | l.352 | l.352 | l.352 | l.352 | l.352 |
| `cuewrite.one_toast` | l.286 | l.353 | l.353 | l.353 | l.353 | l.353 |
| `cuewrite.out_long` | l.287 | l.354 | l.354 | l.354 | l.354 | l.354 |
| `cuewrite.swapped` | l.288 | l.355 | l.355 | l.355 | l.355 | l.355 |
| `cuewrite.absent` | l.289 | l.356 | l.356 | l.356 | l.356 | l.356 |
| `cuewrite.appeared` | l.290 | l.357 | l.357 | l.357 | l.357 | l.357 |
| `cuewrite.one_unreadable` | l.291 | l.358 | l.358 | l.358 | l.358 | l.358 |
| `cuewrite.asan` | l.292 | l.359 | l.359 | l.359 | l.359 | l.359 |
| `cuewrite.full_stick` | l.294 | l.361 | l.361 | l.361 | l.361 | l.361 |
| `cuewrite.size_limit` | l.296 | l.363 | l.363 | l.363 | l.363 | l.363 |
| `cuewrite.remount_fails` | l.298 | l.365 | l.365 | l.365 | l.365 | l.365 |
| `cuewrite.holds_old` | l.299 | l.366 | l.366 | l.366 | l.366 | l.366 |
| `cuewrite.lost_said` | l.300 | l.367 | l.367 | l.367 | l.367 | l.367 |
| `lossless.copies` | l.302 | l.369 | l.369 | l.369 | l.369 | l.369 |
| `usb.sim_$L` | l.304 | l.371 | l.371 | l.371 | l.371 | l.371 |
| `lossless.rate` | l.306 | l.373 | l.373 | l.373 | l.373 | l.373 |
| `diag.sim` | l.308 | l.375 | l.375 | l.375 | l.375 | l.375 |
| `cdj.sim` | l.309 | l.376 | l.376 | l.376 | l.376 | l.376 |
| `soak.real` | l.310 | l.377 | l.377 | l.377 | l.377 | l.377 |
| `ui.own_artwork` | l.311 | l.378 | l.378 | l.378 | l.378 | l.378 |
| `art.real` | l.313 | l.380 | l.380 | l.380 | l.380 | l.380 |
| `deck.x32` | l.327 | l.394 | l.394 | l.394 | l.394 | l.394 |
| `rq_table.x32` | l.328 | l.395 | l.395 | l.395 | l.395 | l.395 |
| `sinc_table.x32` | - | l.396 | l.396 | l.396 | l.396 | l.396 |
| `sync_link.x32` | l.329 | l.397 | l.397 | l.397 | l.397 | l.397 |
| `plnet.x32` | l.330 | l.398 | l.398 | l.398 | l.398 | l.398 |
| `beatclaim.x32` | l.331 | l.399 | l.399 | l.399 | l.399 | l.399 |
| `transport.x32` | - | l.400 | l.400 | l.400 | l.400 | l.400 |
| `scratch.x32` | l.332 | l.401 | l.401 | l.401 | l.401 | l.401 |
| `src.x32` | l.333 | l.402 | l.402 | l.402 | l.402 | l.402 |
| `keylock.x32_splice` | - | l.403 | l.403 | l.403 | l.403 | l.403 |
| `keylock.x32` | l.334 | l.404 | l.404 | l.404 | l.404 | l.404 |
| `cues.x32` | l.335 | l.405 | l.405 | l.405 | l.405 | l.405 |
| `jog.x32` | l.336 | l.406 | l.406 | l.406 | l.406 | l.406 |
| `ledproto.x32` | l.337 | l.407 | l.407 | l.407 | l.407 | l.407 |
| `audio_safety.x32` | l.338 | l.408 | l.408 | l.408 | l.408 | l.408 |
| `display_safety.x32` | l.339 | l.409 | l.409 | l.409 | l.409 | l.409 |
| `ladder.x32` | l.340 | l.410 | l.410 | l.410 | l.410 | l.410 |
| `input_tool.x32` | l.341 | l.411 | l.411 | l.411 | l.411 | l.411 |
| `art.x32` | l.342 | l.412 | l.412 | l.412 | l.412 | l.412 |
| `parser.fuzz_x32` | l.343 | l.413 | l.413 | l.413 | l.413 | l.413 |
| `ui.x32` | l.344 | l.414 | l.414 | l.414 | l.414 | l.414 |
| `player.x32` | l.345 | l.415 | l.415 | l.415 | l.415 | l.415 |
| `transport.sim_x32` | - | l.416 | l.416 | l.416 | l.416 | l.416 |
| `transport.sim_slip_x32` | - | l.417 | l.417 | l.417 | l.417 | l.417 |
| `ram.long_mp3` | l.347 | l.419 | l.419 | l.419 | l.419 | l.419 |
| `ram.sessions` | l.351 | l.423 | l.423 | l.423 | l.423 | l.423 |
| `twoaddr.x32` | - | l.429 | l.429 | l.429 | l.429 | l.429 |
| `mdj900.x32` | - | l.433 | l.433 | l.433 | l.433 | l.433 |
| `frames.x32` | - | l.434 | l.434 | l.434 | l.434 | l.434 |
| `rotary.sim_x32` | - | l.435 | l.435 | l.435 | l.435 | l.435 |
| `jog.arm` | l.365 | l.447 | l.447 | l.447 | l.447 | l.447 |
| `probe.arm` | l.366 | l.448 | l.448 | l.448 | l.448 | l.448 |
| `probe.arm_one_cpu` | l.367 | l.449 | l.449 | l.449 | l.449 | l.449 |
| `probe.arm926` | l.368 | l.450 | l.450 | l.450 | l.450 | l.450 |
| `mysetting.arm` | l.369 | l.451 | l.451 | l.451 | l.451 | l.451 |
| `hatch.arm` | l.370 | l.452 | l.452 | l.452 | l.452 | l.452 |
| `ledproto.arm` | l.371 | l.453 | l.453 | l.453 | l.453 | l.453 |
| `audio_safety.arm` | l.372 | l.454 | l.454 | l.454 | l.454 | l.454 |
| `display_safety.arm` | l.373 | l.455 | l.455 | l.455 | l.455 | l.455 |
| `ladder.arm` | l.374 | l.456 | l.456 | l.456 | l.456 | l.456 |
| `input_tool.arm` | l.375 | l.457 | l.457 | l.457 | l.457 | l.457 |
| `netd.arm` | l.376 | l.458 | l.458 | l.458 | l.458 | l.458 |
| `src.arm` | l.377 | l.459 | l.459 | l.459 | l.459 | l.459 |
| `sync_link.arm` | l.378 | l.460 | l.460 | l.460 | l.460 | l.460 |
| `beatclaim.arm` | l.379 | l.461 | l.461 | l.461 | l.461 | l.461 |
| `transport.arm` | - | l.462 | l.462 | l.462 | l.462 | l.462 |
| `transport.sim_arm` | - | l.463 | l.463 | l.463 | l.463 | l.463 |
| `transport.sim_slip_arm` | - | l.464 | l.464 | l.464 | l.464 | l.464 |
| `keylock.arm` | - | l.465 | l.465 | l.465 | l.465 | l.465 |
| `atomics.arm` | l.380 | l.466 | l.466 | l.466 | l.466 | l.466 |
| `rq_table.arm` | l.381 | l.467 | l.467 | l.467 | l.467 | l.467 |
| `crc_table.arm` | - | l.468 | l.468 | l.468 | l.468 | l.468 |
| `sinc_table.arm` | - | l.469 | l.469 | l.469 | l.469 | l.469 |
| `bigfont.arm` | - | l.470 | l.470 | l.470 | l.470 | l.470 |
| `scratch.arm` | l.382 | l.471 | l.471 | l.471 | l.471 | l.471 |
| `deck.arm` | l.383 | l.472 | l.472 | l.472 | l.472 | l.472 |
| `player.arm` | l.384 | l.473 | l.473 | l.473 | l.473 | l.473 |
| `stacks.mp3` | l.385 | l.474 | l.474 | l.474 | l.474 | l.474 |
| `stacks.beat_thread` | l.387 | l.476 | l.476 | l.476 | l.476 | l.476 |
| `player.real_arm` | l.391 | l.480 | l.480 | l.480 | l.480 | l.480 |
| `mdj900.arm` | - | l.481 | l.481 | l.481 | l.481 | l.481 |
| `rotary.sim_arm` | - | l.482 | l.482 | l.482 | l.482 | l.482 |
| `frames.arm` | - | l.483 | l.483 | l.483 | l.483 | l.483 |
| `replace.order` | l.392 | l.484 | l.484 | l.484 | l.484 | l.484 |
| `replace.new_folder` | l.393 | l.485 | l.485 | l.485 | l.485 | l.485 |
| `replace.settings` | l.394 | l.486 | l.486 | l.486 | l.486 | l.486 |
| `replace.diag_new` | l.395 | l.487 | l.487 | l.487 | l.487 | l.487 |
| `replace.diag_folder` | l.396 | l.488 | l.488 | l.488 | l.488 | l.488 |
| `replace.diag_second` | l.397 | l.489 | l.489 | l.489 | l.489 | l.489 |
| `stickwrite.arm` | l.398 | l.490 | l.490 | l.490 | l.490 | l.490 |
| `prolink.captures_arm` | l.400 | l.492 | l.492 | l.492 | l.492 | l.492 |
| `prolink_net.arm` | l.403 | l.495 | l.495 | l.495 | l.495 | l.495 |
| `prolink_net.waits_arm` | - | l.496 | l.496 | l.496 | l.496 | l.496 |
| `twoaddr.arm` | - | l.499 | l.499 | l.499 | l.499 | l.499 |
| `syscall_audit.arm` | l.406 | l.502 | l.502 | l.502 | l.502 | l.502 |
| `stacks.real` | l.407 | l.503 | l.503 | l.503 | l.503 | l.503 |
| `cost.no_soft_float` | l.420 | l.516 | l.516 | l.516 | l.516 | l.516 |
| `cost.build` | l.426 | l.522 | l.522 | l.522 | l.522 | l.522 |
| `cost.deck_frame` | l.432 | l.528 | l.528 | l.528 | l.528 | l.528 |
| `cost.panel_copy` | - | l.532 | l.532 | l.532 | l.532 | l.532 |
| `cost.master_tempo` | - | l.536 | l.536 | l.536 | l.536 | l.536 |
| `cost.master_tempo_192k` | l.440 | l.540 | l.540 | l.540 | l.540 | l.540 |
| `cost.tempo_periods` | - | l.550 | l.550 | l.550 | l.550 | l.550 |
| `cost.mp3` | l.444 | l.555 | l.555 | l.555 | l.555 | l.555 |
| `cost.flac` | l.448 | l.559 | l.559 | l.559 | l.559 | l.559 |
| `cost.flac_192k` | l.453 | l.564 | l.564 | l.564 | l.564 | l.564 |
| `cost.word_copies` | l.456 | l.567 | l.567 | l.567 | l.567 | l.567 |
| "source.frame_gate": `pass.$k` has it since release A65 | - | l.571 | l.571 | l.571 | l.571 | l.571 |
| `deck.key_step` | - | l.575 | l.575 | l.575 | l.575 | l.575 |
| `beats.key_shift_3000` | - | l.578 | l.578 | l.578 | l.578 | l.578 |
| `beats.key_shift_20000` | - | l.579 | l.579 | l.579 | l.579 | l.579 |
| `span.host` | - | l.586 | l.586 | l.586 | l.586 | l.586 |
| `span.x32` | - | l.587 | l.587 | l.587 | l.587 | l.587 |
| `span.arm` | - | l.589 | l.589 | l.589 | l.589 | l.589 |
| `deck.shown_frame` | - | l.592 | l.592 | l.592 | l.592 | l.592 |
| `source.shown_frame` | - | l.593 | l.593 | l.593 | l.593 | l.593 |
| `cost.tempo_window` | - | l.606 | l.606 | l.606 | l.606 | l.606 |
| `reader.host` | - | l.615 | l.615 | l.615 | l.615 | l.615 |
| `reader.tsan` | - | l.616 | l.616 | l.616 | l.616 | l.616 |
| `reader.x32` | - | l.617 | l.617 | l.617 | l.617 | l.617 |
| `reader.arm` | - | l.619 | l.619 | l.619 | l.619 | l.619 |
| `jogrec.host` | - | l.621 | l.621 | l.621 | l.621 | l.621 |
| `jogrec.x32` | - | l.622 | l.622 | l.622 | l.622 | l.622 |
| `jogrec.arm` | - | l.624 | l.624 | l.624 | l.624 | l.624 |
| `jogrec.sim` | - | l.626 | l.626 | l.626 | l.626 | l.626 |
| `jogrec.sim_arm` | - | l.628 | l.628 | l.628 | l.628 | l.628 |
| `order.sim` | - | l.630 | l.630 | l.630 | l.630 | l.630 |
| `source.one_reader` | - | l.631 | l.631 | l.631 | l.631 | l.631 |
| `source.deck_writes_locked` | - | l.632 | l.632 | l.632 | l.632 | l.632 |
| `source.reader_rules` | - | l.633 | l.633 | l.633 | l.633 | l.633 |
| `order.sim_x32` | - | l.634 | l.634 | l.634 | l.634 | l.634 |
| `order.sim_arm` | - | l.636 | l.636 | l.636 | l.636 | l.636 |
| `farjump.host` | - | l.644 | l.644 | l.644 | l.644 | l.644 |
| `farjump.x32` | - | l.645 | l.645 | l.645 | l.645 | l.645 |
| `farjump.arm` | - | l.647 | l.647 | l.647 | l.647 | l.647 |
| `rdmain.host` | - | l.655 | l.655 | l.655 | l.655 | l.655 |
| `rdmain.tsan` | - | l.656 | l.656 | l.656 | l.656 | l.656 |
| `rdmain.x32` | - | l.657 | l.657 | l.657 | l.657 | l.657 |
| `rdmain.arm` | - | l.659 | l.659 | l.659 | l.659 | l.659 |
| `source.reader_start` | - | l.661 | l.661 | l.661 | l.661 | l.661 |
| "source.deck_only_keys": `rdmain.host` [8] has it since release A65 | - | l.662 | l.662 | l.662 | l.662 | l.662 |
| `source.priorities` | - | l.663 | l.663 | l.663 | l.663 | l.663 |
| `source.unlocked_closed` | - | l.664 | l.664 | l.664 | l.664 | l.664 |
| `nudge.host` | - | l.671 | l.671 | l.671 | l.671 | l.671 |
| `nudge.x32` | - | l.672 | l.672 | l.672 | l.672 | l.672 |
| `nudge.arm` | - | l.674 | l.674 | l.674 | l.674 | l.674 |
| `nudge.sim` | - | l.676 | l.676 | l.676 | l.676 | l.676 |
| `nudge.sim_arm` | - | l.678 | l.678 | l.678 | l.678 | l.678 |
| `mirror.host` | - | l.686 | l.686 | l.686 | l.686 | l.686 |
| `mirror.x32` | - | l.687 | l.687 | l.687 | l.687 | l.687 |
| `mirror.arm` | - | l.689 | l.689 | l.689 | l.689 | l.689 |
| `backspin.host` | - | l.691 | l.691 | l.691 | l.691 | l.691 |
| `backspin.x32` | - | l.692 | l.692 | l.692 | l.692 | l.692 |
| `backspin.arm` | - | l.694 | l.694 | l.694 | l.694 | l.694 |
| `knob.host` | - | l.696 | l.696 | l.696 | l.696 | l.696 |
| `knob.x32` | - | l.697 | l.697 | l.697 | l.697 | l.697 |
| `knob.arm` | - | l.699 | l.699 | l.699 | l.699 | l.699 |
| `backspin.sim` | - | l.701 | l.701 | l.701 | l.701 | l.701 |
| `backspin.sim_arm` | - | l.703 | l.703 | l.703 | l.703 | l.703 |
| `knob.sim` | - | l.705 | l.705 | l.705 | l.705 | l.705 |
| `knob.sim_arm` | - | l.707 | l.707 | l.707 | l.707 | l.707 |
| `stepup.sim` | - | l.709 | l.709 | l.709 | l.709 | l.709 |
| `stepup.sim_arm` | - | l.711 | l.711 | l.711 | l.711 | l.711 |
| `nudge.no_switch` | - | l.713 | l.713 | l.713 | l.713 | l.713 |
| `vinyloff.sim` | - | l.716 | l.716 | l.716 | l.716 | l.716 |
| `vinyloff.sim_arm` | - | l.718 | l.718 | l.718 | l.718 | l.718 |
| `fillorder.host` | - | l.722 | l.722 | l.722 | l.722 | l.722 |
| `fillorder.x32` | - | l.723 | l.723 | l.723 | l.723 | l.723 |
| `fillorder.arm` | - | l.725 | l.725 | l.725 | l.725 | l.725 |
| `fillorder.sim` | - | l.727 | l.727 | l.727 | l.727 | l.727 |
| `fillorder.sim_arm` | - | l.729 | l.729 | l.729 | l.729 | l.729 |
| `silentstop.sim` | - | - | l.731 | l.731 | l.731 | l.731 |
| `silentstop.sim_arm` | - | - | l.733 | l.733 | l.733 | l.733 |
| `source.decoder_margins` | - | l.731 | l.735 | l.735 | l.735 | l.735 |
| `aulog.host` | - | l.734 | l.738 | l.738 | l.738 | l.738 |
| `aulog.x32` | - | l.735 | l.739 | l.739 | l.739 | l.739 |
| `aulog.arm` | - | l.737 | l.741 | l.741 | l.741 | l.741 |
| `aulog.ring_tsan` | - | l.739 | l.743 | l.743 | l.743 | l.743 |
| "source.audio_no_print": `clang.audio_thread` and `source.audio_lines` have it since release A65 | - | l.740 | l.744 | l.744 | l.744 | l.744 |
| `trackend.sim` | - | l.743 | l.747 | l.747 | l.747 | l.747 |
| `trackend.sim_arm` | - | l.745 | l.749 | l.749 | l.749 | l.749 |
| `noinline.host` | - | l.747 | l.751 | l.751 | l.751 | l.751 |
| `noinline.arm` | - | l.748 | l.752 | l.752 | l.752 | l.752 |
| `decksnap.host` | - | l.749 | l.753 | l.753 | l.753 | l.753 |
| `decksnap.x32` | - | l.750 | l.754 | l.754 | l.754 | l.754 |
| `decksnap.arm` | - | l.752 | l.756 | l.756 | l.756 | l.756 |
| `lockalloc.host` | - | l.754 | l.758 | l.758 | l.758 | l.758 |
| `lockalloc.x32` | - | l.755 | l.759 | l.759 | l.759 | l.759 |
| `lockalloc.arm` | - | l.757 | l.761 | l.761 | l.761 | l.761 |
| `stickmount.host` | - | l.759 | l.763 | l.763 | l.763 | l.763 |
| `stickmount.arm` | - | l.761 | l.765 | l.765 | l.765 | l.765 |
| `stickmount.real` | - | l.765 | l.769 | l.769 | l.769 | l.769 |
| `stickmount.real_arm` | - | l.767 | l.771 | l.771 | l.771 | l.771 |
| `lockalloc.real` | - | l.769 | l.773 | l.773 | l.773 | l.773 |
| `lockalloc.real_arm` | - | l.771 | l.775 | l.775 | l.775 | l.775 |
| `diag.host` | - | l.774 | l.778 | l.778 | l.778 | l.778 |
| `diag.x32` | - | l.775 | l.779 | l.779 | l.779 | l.779 |
| `diag.arm` | - | l.777 | l.781 | l.781 | l.781 | l.781 |
| `scripts.parse` | - | l.782 | l.786 | l.786 | l.786 | l.786 |
| `scripts.parse_box` | - | l.784 | l.788 | l.788 | l.788 | l.788 |
| `release.finish` | - | l.786 | l.790 | l.790 | l.790 | l.790 |
| `netd.procs` | - | l.788 | l.792 | l.792 | l.792 | l.792 |
| `netd.procs_x32` | - | l.789 | l.793 | l.793 | l.793 | l.793 |
| `netd.procs_arm` | - | l.791 | l.795 | l.795 | l.795 | l.795 |
| `library.pins_self` | - | l.796 | l.800 | l.800 | l.800 | l.800 |
| `library.scan_self` | - | l.797 | l.801 | l.801 | l.801 | l.801 |
| `library.scan` | - | l.798 | l.802 | l.802 | l.802 | l.802 |
| `stickmount.diag` | - | l.800 | l.804 | l.804 | l.804 | l.804 |
| `stickmount.diag_arm` | - | l.802 | l.806 | l.806 | l.806 | l.806 |
| `refresh_retry.host` | - | - | l.812 | l.812 | l.812 | l.812 |
| `refresh_retry.x32` | - | - | l.813 | l.813 | l.813 | l.813 |
| `refresh_retry.arm` | - | - | l.815 | l.815 | l.815 | l.815 |
| `source.refresh_retry` | - | - | l.817 | l.817 | l.817 | l.817 |
| `preroll.host` | - | - | l.818 | l.818 | l.818 | l.818 |
| `preroll.x32` | - | - | l.819 | l.819 | l.819 | l.819 |
| `preroll.arm` | - | - | l.821 | l.821 | l.821 | l.821 |
| `framerec.host` | - | - | l.823 | l.823 | l.823 | l.823 |
| `framerec.x32` | - | - | l.824 | l.824 | l.824 | l.824 |
| `framerec.arm` | - | - | l.826 | l.826 | l.826 | l.826 |
| `jumpplan.sim` | - | - | l.828 | l.828 | l.828 | l.828 |
| `jumpplan.sim_arm` | - | - | l.830 | l.830 | l.830 | l.830 |
| `source.jump_plan` | - | - | l.832 | l.832 | l.832 | l.832 |
| `jumpplan.part2` | - | - | l.833 | l.833 | l.833 | l.833 |
| `jumpplan.part2_arm` | - | - | l.835 | l.835 | l.835 | l.835 |
| `source.jump_plan_fixes` | - | - | l.837 | l.837 | l.837 | l.837 |
| `source.thread_counts` | - | - | l.838 | l.838 | l.838 | l.838 |
| `source.plays_backwards` | - | - | l.839 | l.839 | l.839 | l.839 |
| `release.pins_test` | - | - | l.843 | l.843 | l.843 | l.843 |
| `pause.host` | - | - | - | l.848 | l.848 | l.848 |
| `pause.x32` | - | - | - | l.849 | l.849 | l.849 |
| `pause.arm` | - | - | - | l.851 | l.851 | l.851 |
| `pause.sim` | - | - | - | l.853 | l.853 | l.853 |
| `pause.sim_arm` | - | - | - | l.855 | l.855 | l.855 |
| `transport.play_on_loop` | - | - | - | l.857 | l.857 | l.857 |
| `deck.rev_heard` | - | - | - | l.858 | l.858 | l.858 |
| `reader.reads_first` | - | - | - | l.859 | l.859 | l.859 |
| `beat0.sim` | - | - | - | l.860 | l.860 | l.860 |
| `beat0.sim_arm` | - | - | - | l.862 | l.862 | l.862 |
| `lockalloc.lines` | - | - | - | l.864 | l.864 | l.864 |
| `lockalloc.pause` | - | - | - | l.865 | l.865 | l.865 |
| `cost.pause` | - | - | - | l.877 | l.877 | l.877 |
| `aulog.tsan` | - | - | - | l.885 | l.885 | l.885 |
| `calldip.host` | - | - | - | l.890 | l.890 | l.890 |
| `calldip.x32` | - | - | - | l.891 | l.891 | l.891 |
| `calldip.arm` | - | - | - | l.893 | l.893 | l.893 |
| `calldip.sim` | - | - | - | l.895 | l.895 | l.895 |
| `calldip.sim_arm` | - | - | - | l.897 | l.897 | l.897 |
| `lockalloc.calls` | - | - | - | l.899 | l.899 | l.899 |
| `cost.loop_dip` | - | - | - | l.910 | l.910 | l.910 |
| `gate.no_sanitizer_options` | - | - | - | l.914 | l.914 | l.914 |
| `cost.halving` | - | - | - | l.925 | l.925 | l.925 |
| `halving.sim` | - | - | - | l.934 | l.934 | l.934 |
| `halving.sim_arm` | - | - | - | l.936 | l.936 | l.936 |
| `cost.halving_in_phase` | - | - | - | l.951 | l.951 | l.951 |
| `synth_stick.host` | - | - | - | - | - | l.959 |
| `source_buttons.sim` | - | - | - | - | - | l.960 |
| `source_buttons.sim_arm` | - | - | - | - | - | l.962 |
| `linkhold.host` | - | - | - | - | - | l.964 |
| `linkhold.x32` | - | - | - | - | - | l.965 |
| `linkhold.arm` | - | - | - | - | - | l.967 |
| `linkhold.tsan` | - | - | - | - | - | l.969 |
| `loadoff.host` | - | - | - | - | - | l.972 |
| `loadoff.x32` | - | - | - | - | - | l.973 |
| `loadoff.arm` | - | - | - | - | - | l.975 |
| `loadoff.tsan` | - | - | - | - | - | l.977 |
| `syncsum.sim` | - | - | - | - | - | l.978 |
| `syncsum.sim_arm` | - | - | - | - | - | l.980 |
| `libram.host` | - | - | - | - | - | l.984 |
| `libram.x32` | - | - | - | - | - | l.985 |
| `libram.arm` | - | - | - | - | - | l.987 |
| `mp3alloc.host` | - | - | - | - | - | l.989 |
| `mp3alloc.x32` | - | - | - | - | - | l.990 |
| `mp3alloc.arm` | - | - | - | - | - | l.992 |
| `job.host` | - | - | - | - | - | l.994 |
| `job.x32` | - | - | - | - | - | l.995 |
| `job.arm` | - | - | - | - | - | l.997 |
| `job.tsan` | - | - | - | - | - | l.999 |
| `source.audio_stop` | - | - | - | - | - | l.1000 |
| `linkreply.host` | - | - | - | - | - | l.1001 |
| `linkreply.x32` | - | - | - | - | - | l.1003 |
| `linkreply.arm` | - | - | - | - | - | l.1005 |
| `linkreply.tsan` | - | - | - | - | - | l.1007 |
| `linksort.host` | - | - | - | - | - | l.1008 |
| `linksort.x32` | - | - | - | - | - | l.1009 |
| `linksort.arm` | - | - | - | - | - | l.1011 |
| `linksort.tsan` | - | - | - | - | - | l.1013 |
| `cost.library_build` | - | - | - | - | - | l.1018 |
| `cost.library_sort` | - | - | - | - | - | l.1023 |
| `cost.library_load` | - | - | - | - | - | l.1025 |
| `cost.playlist_frame` | - | - | - | - | - | l.1028 |
| `cost.browser_frame` | - | - | - | - | - | l.1031 |
| "source.nine_files": `source.folders` has it since release A65 | - | - | - | - | - | l.1036 |
| `badlen.host` | - | - | - | - | - | l.1039 |
| `badlen.x32` | - | - | - | - | - | l.1040 |
| `badlen.arm` | - | - | - | - | - | l.1042 |
| `src.lengths_x32` | - | - | - | - | - | l.1044 |
| `src.lengths_asan` | - | - | - | - | - | l.1045 |
| `private.no_leftovers` | - | - | - | - | - | l.1046 |
| `docs.player_files` | l.464 | l.809 | l.848 | l.959 | l.959 | l.1052 |
| `docs.tools` | l.466 | l.811 | l.850 | l.961 | l.961 | l.1054 |
| `tree.unchanged` | l.468 | l.813 | l.852 | l.963 | l.963 | l.1056 |
| `vm_check.at_end` | - | l.815 | l.854 | l.965 | l.965 | l.1058 |

## The old file's own comments

Comments of release A63's verify.sh that the new one does not carry, by their line: why a check stood where it did, what
stood there before, and the texts of its head.

l.2: verify.sh — rebuild and check everything in this project from scratch: the no-brick gates (docs/SAFETY.md), the

l.3: firmware images (the cleared one must come out byte for byte as released), the player on the host, as a 32-bit

l.4: binary and as ARMv5 under qemu, the boot scripts under the box's own BusyBox.

l.5: ./verify.sh <Gemini's cdmpnext_update_6.10.gci> <export.pdb> <ANLZ.EXT> <ANLZ.DAT>

l.6: Optional: MDJ_REAL=dir (real tracks: section 6), CK_BUSYBOX_ROOT=dir (default: the stock rootfs unpacked here).

l.7: Toolchain: setup.sh. Every step prints PASS / FAIL / skip; the exit code is the number of failures (99 for a

l.8: development run without any: it never exits 0). Exit 75 with a last line "== refused ...": no leg ran, the gate VM

l.9: being busy with the CDJ emulator, its lock being another's or the emulator's entry scripts not patched to take it

l.10: (DECISIONS Q165, below); a run with 75 failures ends "== done: 75 failure(s) ..." instead.

l.11: A leg that docs/SAFETY.md relies on (the logger test, the boot emulator, the ARM runs under qemu) may not be
skipped:

l.12: a missing prerequisite there is a FAIL. MDJ_DEV=1 turns those into skips for a quick development run — such a run

l.13: says so at the end, clears nothing (SAFETY G1) and never exits 0. The only skips a release run allows are player

l.14: legs (real tracks, artwork, fonts): the last line says whether the run clears a player image too. MDJ_CLEAR=player

l.15: makes those legs required as well, so that an exit code of 0 alone clears a player image.

l.35: (test player 6h) no sanitizer option of the caller reaches a leg (each leg a subshell of this run): the leg after
6h's CPU leg pins it

l.36: the run must leave the tree as it found it (checked in §10): every build and test output goes to $W. logs/ is

l.37: excluded, since that is where a run's own output may be written, and so is ./.git, a directory or a worktree's
file

l.38: (Addendum 56: version control's own files change under a `git status` or an editor during a run; they are not the
tree).

l.39: For a tree without a .git the two lists are what they were before. release/manifest.sh computes the same hash.

l.58: the cleared instrumentation image (docs/RELEASES.md): this tree must rebuild it byte for byte

l.60: the add-on image (Addendum 50; rebuilt for release A62, Addendum 94)

l.64: a skip of a leg SAFETY relies on is a failure unless this is a development run

l.66: a player leg: skipped in an ordinary release run (which then clears only the instrumentation image), required with

l.69: each check runs in a subshell: an `exit` inside one ends that check, never the whole run

l.70: pair_pinned (release A63's second step; DECISIONS Q290, one way to share a word between threads): a leg that pins
a relaxed load or store pins it as MDJ_LOAD or MDJ_STORE, held to what the written-out builtins pinned before:
mdj_thread.h defines the two as the relaxed __atomic builtins, and nothing else in src/ defines or undefines either (the
legs run it in player/). psrc, pcnt, pocc (release A63's third step; DECISIONS Q290, the file split): the player's own
source is src/mdj_player.c and its eight parts, src/app_*.h; psrc is the nine together, from the tree's root or from
player/, and fails when one of the eight is missing or empty; pcnt counts the lines that match in them, pocc the
matches: every leg that counted something in mdj_player.c, or wanted it absent there, counts it over the nine, and a
missing file is no number, so it never passes for absent (the parts themselves are pinned by the leg after release A63's
second step's; since release A65 tests/source_words.py stands in the place of these four) nowrite (release A63's fix round): a Python script run so that it fails (97) where it opens a file to
write or starts a program.

l.75: the lock's legs (DECISIONS Q165) come after the stock file's check: should the check let the refusal leg's own run
of

l.76: verify.sh through, that run stops there (its inputs are none) instead of running this leg again

l.149: DECISIONS Q85: the library's facts the legs below compare, from the export and pinned (tests/libpin.py);
MDJ_REAL's three tracks found by what they are (tests/real_tracks.py)

l.439: qemu gate: a trivial static ARM binary must run. If not, the ARM legs can't run here at all: a FAIL in a release
run

l.440: (MDJ_DEV=1: a skip). A test binary that fails under a working qemu is a FAIL of that test, never a skip (Addendum
45:

l.441: the old gate used jog_test itself, so a real failure of it turned every ARM leg into a skip).

l.507: soft-float / 64-bit division audit of the hot headers: compile to objects, list helper calls

l.525: armcount gave a count (an empty one is a FAIL)

l.542: the keylock's search spread over the periods (test player 5, FINDINGS Addendum 76 §1): the largest 256-frame
period of the keylock alone, its

l.543: instructions between two calls of cpu_bench_mark() in the qemu log (bench/periodmax.c), at +2, +6 and -6 %, and
the library's order (the whole

l.544: search when a sequence is made) at +6 % as the control that the measure sees an unspread search

l.572: test player 5's Build C (FINDINGS Addendum 76 §19): legs added here, after §9, so that the line numbers the
builds before it, the

l.573: verifier and Addendum 76 cite for the legs above stay valid; each runs as the legs of its kind above (§5's
deck_test, §6's sessions on the

l.574: stick layout)

l.583: test player 5.1 (FINDINGS Addendum 77 §9-§13): legs added here, after Build C's, so that the line numbers the
builds and Addenda before it cite

l.584: for the legs above stay valid; each runs as the legs of its kind above (§5's tests in the host, ASan+UBSan,
32-bit and ARMv5 builds, §9's CPU budget)

l.594: the keylock's cost through the decoded window (test player 5.1, FINDINGS Addendum 77 §10-§12): cpu_bench
keylock_deck, the deck as the player renders

l.595: it through a window made by hand (no decoder), its 256-frame periods split at cpu_bench_mark() in the qemu log
(bench/periodmax.c, §9's leg)

l.611: test player 6a (FINDINGS Addendum 78 §1, §2): legs added here, after test player 5.1's, so that the line numbers
the builds and Addenda

l.612: before it cite for the legs above stay valid; each runs as the legs of its kind above (§5's tests on the host,
under ASan+UBSan and

l.613: ThreadSanitizer, §7's 32-bit, §8's ARMv5 under qemu-arm, §5's sims on the synthetic track)

l.640: test player 6a, Build B (FINDINGS Addendum 78 §6, §7): legs added here, after Build A's, so that the line numbers
the builds and Addenda

l.641: before it cite for the legs above stay valid; each runs as the legs of its kind above (§5's tests on the host and
under ASan+UBSan, §7's

l.642: 32-bit, §8's ARMv5 under qemu-arm)

l.651: test player 6a's follow-up (FINDINGS Addendum 78 §11-§15; DECISIONS Q147, Q157; the independent check's M1, M2
and lows): legs added here, after

l.652: Build B's, so that the line numbers cited for the legs above stay valid; each runs as the legs of its kind above
(§5's tests on the host and

l.653: under ASan+UBSan and ThreadSanitizer, §7's 32-bit, §8's ARMv5 under qemu-arm, §5's checks of the source)

l.667: test player 6b (FINDINGS Addendum 79 §1-§3; DECISIONS Q154-Q156, Q160, Q170, Q171): legs added here, after test
player 6a's follow-up's, so

l.668: that the line numbers cited for the legs above stay valid; each runs as the legs of its kind above (§5's tests on
the host and under

l.669: ASan+UBSan, §7's 32-bit, §8's ARMv5 under qemu-arm, §5's sims on the synthetic track)

l.682: test player 6c (FINDINGS Addendum 80 §1-§5; DECISIONS Q174, Q177-Q180, W46): legs added here, after test player
6b's, so that the line

l.683: numbers cited for the legs above stay valid; each runs as the legs of its kind above (§5's tests on the host and
under ASan+UBSan, §7's

l.684: 32-bit, §8's ARMv5 under qemu-arm, §5's sims on the synthetic track)

l.714: test player 6c's follow-up (FINDINGS Addendum 80 §10; DECISIONS Q178, Q181; the independent check's medium and
lows): legs added here, after

l.715: 6c's, so that the line numbers cited above stay valid; each runs as the legs of its kind above

l.720: test player 6d (FINDINGS Addendum 81 §1-§3; the main tree's DECISIONS Q182-Q185: the window's fill order after a
jump and the decoder's urgency,

l.721: Gemini's way): legs added here, after 6c's follow-up's, so that the line numbers cited above stay valid; each
runs as the legs of its kind above

l.736: release A59 (FINDINGS Addendum 82): legs added here, after test player 6d's, so that the line numbers cited above
stay valid; each runs

l.737: as the legs of its kind above

l.745: release A59, its second fix step (FINDINGS Addendum 82 §8-§14; DECISIONS Q193-Q196): legs added here, after the
first step's, so that

l.746: the line numbers cited above stay valid; each runs as the legs of its kind above

l.784: release A59, its third fix step (FINDINGS Addendum 82 §16-§19; DECISIONS Q68, Q85, Q96): legs added here, after
the second

l.785: step's, so that the line numbers cited above stay valid; each runs as the legs of its kind above

l.798: release A59, its fourth fix step (FINDINGS Addendum 82 §22-§23; DECISIONS Q85; the release's second independent
check, its medium and

l.799: lows): legs added here, after the third step's, so that the line numbers cited above stay valid; each runs as the
legs of its kind above

l.809: test player 6e (FINDINGS Addendum 84; Sander's decision of 2026-12-01, DECISIONS Q202): legs added here, after
release A59's, so that

l.810: the line numbers cited above stay valid; each runs as the legs of its kind above

l.841: release A60 (FINDINGS Addendum 87; Sander's decision of 2026-12-06, DECISIONS Q223): legs added here, after test
player 6f2's, so

l.842: that the line numbers cited above stay valid; each runs as the legs of its kind above

l.845: test player 6g (FINDINGS Addendum 90; Sander's decisions of 2026-12-01 and 2026-12-10, DECISIONS Q199, Q200,
Q226, Q241-Q245, W59): legs

l.846: added here, after release A60's, so that the line numbers cited above stay valid; each runs as the legs of its
kind above

l.867: the audible pause's cost on the ARM926 (test player 6g, FINDINGS Addendum 90 §1): cpu_bench keylock_deck's event
7, the deck paused in CDJ mode

l.868: after 1 s of play, its 13 CD frames over and over, against event 0, the deck playing at the same settings (§9's
cpu_bench_sym.armv5, periodmax)

l.882: test player 6g's second fix round (FINDINGS Addendum 90 §12; its fresh check's L5): a leg added here, after 6g's,
so that the line

l.883: numbers cited above stay valid; it runs as the --ring leg (743)

l.888: test player 6h (FINDINGS Addendum 91; DECISIONS Q251-Q253): its legs added here, after 6g's, so that the line
numbers cited above stay valid

l.901: the loop dip's cost on the ARM926 (test player 6h, FINDINGS Addendum 91 §2): cpu_bench keylock_deck's event 8, a
0.1 s loop repeating with the dip,

l.902: against event 9, the same loop 4,000 frames long (under the dip's length: its hard join), at +6 % on the plain
path and with MASTER TEMPO

l.915: a halving's jump on the ARM926 (6h's check, its note: the hold without a division a frame; FINDINGS Addendum 91
§9): cpu_bench keylock_deck's

l.916: event 10, a 4,000-frame loop set every 0.4 s around the playhead and halved with its end 1,000 frames behind it
(the jump), against event 11,

l.917: the same with the end 1,000 frames ahead (no jump), at tempo 0 (the plain copy path: the jump's cost stands out)

l.930: release A61 (FINDINGS Addendum 92; DECISIONS Q258): its legs added here, after 6h's, so that the line numbers
cited above stay valid; each runs as

l.931: the legs of its kind above (6h's fresh look, work/tp6h/patches/CHECK2_6H.md, its L-D: the in-phase landing of
DECISIONS Q257 had no session through

l.932: the player and no cost leg)

l.939: the in-phase landing's cost on the ARM926 (release A61, FINDINGS Addendum 92; 6h's fresh look's L-D): cpu_bench
keylock_deck's event 12, event 10

l.940: with QUANTIZE on and a 120 BPM grid (the jump lands in phase: a 64-bit remainder where its pre-fade ends),
against event 11 (no jump) and event 10

l.941: (the same jump on in + 69), at tempo 0; the bench's own count says the jumps were armed to land in phase
(event 12) and not (event 10)

l.956: test player 6i (FINDINGS Addendum 96; DECISIONS Q274): its legs added here, after A61's, so that the line numbers
cited above stay valid; each

l.957: runs as the legs of its kind above. Its sticks are synthetic (tests/synth_stick.py, made in $W: no library of
anyone's)

l.970: test player 6k (FINDINGS Addendum 98; DECISIONS Q282-Q285): its legs added here, after 6i's, so that the line
numbers cited above stay valid; each

l.971: runs as the legs of its kind above. Its sticks are synthetic (tests/synth_stick.py, made in $W: no library of
anyone's)

l.982: release A63's second step (FINDINGS Addendum 99 §2; DECISIONS Q288, Q290-Q292): its legs added here, after 6k's,
so that the line numbers cited

l.983: above stay valid; each runs as the legs of its kind above. Its inputs are synthetic (tests/bigpdb.py,
tests/synth_stick.py, made in $W)

l.1014: the library's and the browser's costs on the ARM926 (release A63's second step, its item 8: the efficiency
review of A63's P4, DECISIONS Q288's

l.1015: speed changes — spd-01 to spd-05 — had no test that fails without them): bench/brbench.c, the player's own
functions, counted as §9 counts

l.1016: (bench/armcount.sh, exact ARMv5 instructions under qemu-arm) over tests/bigpdb.py's exports; each limit failed
on release A63's base; a bench that did nothing fails (bsay, the floors: its second review's L2)

l.1020: bsay: the bench's own line, outside the counter, which drops it and the exit code

l.1035: release A63's third step (FINDINGS Addendum 99 §3; DECISIONS Q290, Q293): its leg added here, after the second
step's, so that the line numbers cited above stay valid

l.1037: release A63's fix round (FINDINGS Addendum 99 §5; its two reviews, REVIEW_A63_PLAYER.md and REVIEW_A63_GATE.md):
its legs added here, after the third step's, so that the

l.1038: line numbers cited above stay valid; each runs as the legs of its kind above. Their inputs are synthetic
(tests/testdata, tests/bigpdb.py, tests/synth_stick.py, made in $W)

l.1066: a development run never exits 0

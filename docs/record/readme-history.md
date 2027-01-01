# The README as it told the story

What `README.md` held until release A65 beside the layout: the project's history from Addendum 45 to 58, and, in its tables, what each script
had come to check and why. It was moved here word for word. What a script does today is in its own head, and what the gate's checks prove in
`docs/gate-checks.md`.

## Rows of the layout tables

> … what version control must never take in | | `release/`

the release scripts: `build_images.sh` (both images, the player built twice, hashes against the pins), `release_run.sh` (a release run of
`verify.sh`), `finish_release.sh` (checks the run, writes the log under a header with the run's own date, zips the project under `mdj/`,
assembles the delivery; since release A59, DECISIONS Q68) and `finish_test.sh` (its test on a copy of the tree in a folder named otherwise:
24 bad cases refused, the good run finished, 31 checks, pinned by its leg; one of the gate's own checkers, HANDOVER.md §7), `manifest.sh`
(verify.sh's tree hash), `check_pins.py` (every document names the pinned images; since release A60 also in the public copy, which leaves
out the maintainer's files: FINDINGS Addendum 87 §3) and `check_pins_test.py` (its test on synthetic trees, the full tree and the public
copy: 27 cases, pinned by its leg; one of the gate's own checkers, HANDOVER.md §7); `REVIEW_PROMPT.md`, the independent review's prompt;
`inputs/*.sha256`, every input the gate uses (HANDOVER.md §5)

| `docs/FINDINGS.md` | the research log: the original findings and Addenda 90 on; how every fact was established |
| `docs/FINDINGS-archive.md` | Addenda 1–57, closed, moved unchanged from `docs/FINDINGS.md` on 2026-11-15 |
| `docs/FINDINGS-archive-2.md` | Addenda 58–89, closed, moved unchanged from `docs/FINDINGS.md` on 2026-12-17 |

> … addenda (not needed to build or verify) | | `logs/`

the verify runs behind Addenda 45–56 (Addendum 55's release run, #10, as `verify_run10.txt`) and, as `verify_addon.txt`, the run that
cleared the current release (Addendum 58's was #16; #15, which passed before the finish script's fix, as `verify_run15.txt`), and run #14,
the VM's baseline before Addendum 58 (`verify_run14.txt`: the bare `verify.sh` output, without the header the other release logs carry; its
tree manifest and times are in FINDINGS Addendum 58 §5)

> … repack that refuses an invalid result, `--selftest` | | `initramfs_rebuild.py`

the kernel LOAD and its initramfs: the one build path (`append_and_pack`), last-member reads, verification against stock, and the one way an
image is written (`write_verified`: verified first, then renamed into place); `append_and_pack`'s `zopfli_opts` (since release A59 the
add-on's builder passes its own, `build_addon_fw.ZOPFLI_OPTS`; since DECISIONS Q240, FINDINGS Addendum 89, the player test builder the same;
the instrumentation builder the module's defaults)

> … files (refuses a logger that breaks `instrument/static_rules.py`) | | `build_addon_fw.py`

**the add-on image** (Addendum 50): stock + `addon/mdj_addon.sh` appended to rc.local + the checker, the read-only report, the player and
the bring-up tools under new names; refuses a block that breaks `addon/static_rules_addon.py` and any member that would replace a stock file
but rc.local; since release A59 (DECISIONS Q90, FINDINGS Addendum 82 §1) it packs the initramfs with zopfli's blocksplittingmax 60
(`ZOPFLI_OPTS`), the same files in a smaller gzip

> … the same files in a smaller gzip | | `build_player_fw.py`

a boot-owning player image, **test builds only** (`--test-only`; refuses names the unit's updater would list); not planned any more, the
add-on is H; since DECISIONS Q240 (FINDINGS Addendum 89) it packs the initramfs as the add-on's builder does (its `ZOPFLI_OPTS`,
blocksplittingmax 60), so the room `verify.sh` §3 prints for this test image is the add-on packing's

> … sources (`--expect`), with stock (`--changed-vs`), extract (`--extract`) | | `packing_check.py`

is an image's initramfs packed as the add-on's builder packs it (DECISIONS Q90, Q240; FINDINGS Addendum 89)? It gunzips the image's
initramfs, packs that cpio again with the installed zopfli (whose version it does not check: setup.sh installs 0.4.3, and the pins hold the
flashed images to its bytes) and the add-on builder's own `ZOPFLI_OPTS`, and wants the image's gzip byte for byte; and (Addendum 89 §10) the
file the stock image's length, the stream ending at its gzip trailer, and after it zeros only, exactly to the region's end; each part that
fails is marked NOT. `verify.sh` §3 runs it on the player test image (exit 0 and `PACKED AS THE ADD-ON` required) and on v2 (exit 1 and `NOT
PACKED AS THE ADD-ON` required); the add-on's own bytes are its pin's

> … the add-on's own bytes are its pin's | | `brick_audit.py`

SAFETY C1–C5 and D1 on the text of everything that runs on the unit (the add-on block included; R8 since Addendum 58: no global sync (in C:
called, as a function pointer or macro, the syscall in any spelling, a sync command string; none at all in the boot scripts); R3 pins the
checker's one `pidof kobs-ng` line and refuses, in the shell scripts, a function or alias named after a stock applet, builtin or binary,
eval, trap, source, `.`, and any PATH but the stock one; both as plainly written: FINDINGS Addendum 58 §1.6 says what R3 is shown to refuse,
and §7 lists some of the spellings they miss; R9 since Addendum 74: the panel driver's buffer, SAFETY D8 — its path, its descriptor, every
mmap, its flip and the pan only on pinned lines of `mdj_fb.h`, its one mapping of the literal 0x3FC00 at offset 0; since test player 5 also
FBIO_WAITFORVSYNC, the kernel's wait for the panel's refresh, measured at the start: its number, its wrapper on fb0's descriptor and the one
line that calls it, at most 12 waits, and since test player 6e (DECISIONS Q202: measured again while no track plays when refused) the one
line of a retry's pass, at most 3 waits; as plainly written, a number built by arithmetic, a path built at run time from pieces that do not
name it, a descriptor reached through /proc/self/fd (R7 refuses /proc paths), and a pinned line moved into another function or called more
often are not seen — and R1 refuses the stock kernel's mxs_viim; since Fable's second opinion on A59 (FINDINGS Addendum 82 §26) R1's and
R9's device numbers are read as the code reads them, makedev's in any C spelling and a mknod's as the box's BusyBox reads it (b, c or u,
decimal with any leading zeros), and R9 refuses a node made for the panel driver by number but on the checker's one pinned stock-parity
line); `--selftest` plants 209 violations (145 before Addendum 74, 175 before test player 5, 194 before Fable's second opinion on A59, 205
before test player 6e), each to be caught by its rule (R9's pinned lines also edited in place), and requires 6 harmless lines unflagged (a
bin path named in prose with no write verb or redirect, a cp source in a bin directory, a plain dmesg piped); `--stockroot` checks the
flash-tool list against the stock rootfs

> … the flash-tool list against the stock rootfs | | `test_firmware.py`

tests of the image tooling (40, the count pinned by `verify.sh` since FINDINGS Addendum 89; 36 before): non-stock input, ROM-valid changes
outside the initramfs, members it must not append, a failed build, the stock file as output, each refused; and the packing each builder asks
for (since Addendum 89, DECISIONS Q240): the add-on's and the player test image's builders the add-on builder's `ZOPFLI_OPTS`, the
instrumentation builder the module's defaults

> … decryptor, the Linux 2.6.31 initramfs unpacker (`imgverify/README.md`) | | `instrument/`

`mdj_logger.sh` (the logger block appended to rc.local; it copies the boot partition when /proc/mtd gives mtd0 under 128 MiB, the first
unit's being 100 MiB, stamps each report "mdj_instrument v2 (FINDINGS Addendum 58)", and since the fourth round, on Sander's decision of
2026-11-12 that the report also reads the CPU clock and the kernel's settings, reads the six CLKCTRL clock registers into `regs.txt`, 19
registers in all, and cpu0's cpufreq rate, governor and available rates, three memory write-back settings and the scheduler settings and
timer_list's `.resolution` and `event_handler` lines into `kparams.txt`: FINDINGS Addendum 58 §18; Sander dropped two reads that were more
than reads, `cpuinfo_cur_freq` and, at the ninth review's triage, `dirty_writeback_centisecs`, both on 2026-11-13, §19), `static_rules.py`
(its 19 allowlisted registers, read once each, through three rules of their own since the ninth review's gate-3: regutil only inside `rr()`,
each `rr` call one literal address, the addresses exactly the allowlist; 37 mutations; not pinned (the narrow review's boot-2): the rr
form's literal 8-hex address clause, which no plant tests alone (a form rule that takes any word, or lower-case hex, passes the selftest,
the allowlist rule then catching the address), and the name's form, a label only (a name rule that takes any word passes it too); and the
allowlist compared as a list, not a count (a count-only compare passes the selftest, and a register swapped for another is then caught only
by test_logger.sh's argument check, `logger.box`)), `test_logger.sh` (51 checks in a chroot of the stock rootfs, each run in its own PID and
mount namespace; the full report binds one of the machine's own `/proc/sys` files read-only over its fake), `stubs/`

> … ### `tools/` | file | what | |---|---| | `mdj_report_check.py`

reads an `MDJ_DEBUG/<n>/` report from the stick and prints the gate of SAFETY §4 item by item (BRINGUP §3), the fuse words decoded (Addendum
48); G1 wants the two copies' "available" sizes equal but in one layout, exactly the first MDJ-900's factory one (copy #0 at 0x300000 and
copy #1 at 0x1580000, kobs-ng's places for a 40 MiB boot area) in that unit's 100 MiB mtd0 and no other (Sander's decisions of 2026-11-07
and 13, FINDINGS Addendum 58 §18), which it names on a `layout:` line; G1 also refuses (UNKNOWN) these, which one kobs-ng dump -v never
prints (lines as kobs-ng words them, copy numbers in 0-9): a structure copy's Valid line or a firmware copy's line twice, a Valid line for a
structure copy but 0 and 1, a structure copy both found and not found, a firmware line for a copy but #0 and #1, a decimal digit other than
0-9 in a copy number (§18's second and third rounds; forms it does not read still pass, as §18 lists, left on record by Sander's decision of
2026-11-13); since the ninth review's fixes it also says UNKNOWN for a dump that lists no firmware copy #0 or #1, as a kobs-ng run cut short
leaves it, whose copies' extents it then cannot check (§19); and, as information only (no gate item, never a verdict), the CPU, AHB and EMI
clocks derived from the six CLKCTRL registers in `regs.txt` and `kparams.txt`'s settings (cpufreq, memory write-back, scheduler,
high-resolution timers; `dirty_writeback_centisecs` no longer among them, an older report's line for it ignored: §19), with one "not in this
report" line on a report without them (§18's fourth round)

> … a report without them (§18's fourth round) | | `test_report_check.py`

its test on synthetic reports (copy #1 across a bad block, copy #1 missing, a ROM boot bit set), of the fuse decode, bit by bit, of G1's
factory-layout exception (case F; in process, 56 layouts that differ from the factory one in one respect refused, each for that respect,
mtd0's size unknown and an mtd0 of 0 B, 39 MiB, one block under 40 MiB, 40, 41, 64 or 127 MiB, or one block either side of 100 MiB among
them, and 2 accepted; through the command line the factory places in a 41, 64 or 127 MiB mtd0 UNKNOWN, and in a 40 MiB one PASS, where they
are kobs-ng's own layout with equal sizes), and of the `kobs_dump.txt` files one kobs-ng dump -v never prints that G1 refuses (cases G and
H: 20 such dumps, each UNKNOWN for its reason, firmware copies #01 and #00 among them; and in case E since the ninth review's fixes three
dumps with copy #1 valid that list no firmware line for copy #0, for copy #1 or for either, G1 UNKNOWN, never PASS), and of that information
section (case I: the RM's operating states, a bypassed clock, HBUS's fractional mode, 29 edge cases, registers missing or damaged,
`kparams.txt` with 18 changes, the timer rule's arms among them, every verdict the same with it and without); case E: 16, case F: 44, case
G: 10, case H: 13, case I: 14 of its 123 checks. Since the ninth review's gate-1 it counts its checks and ends `REPORT CHECK TESTS PASSED
(123 checks)`, which `verify.sh`'s check `report.check` pins, and each list of cases one check runs is pinned by its length; not pinned (the
ninth review's fix round's check and the narrow review's gate-5): which cases and which expected lines each check holds (a case replaced by
another, or an expected line dropped inside a check, keeps every count)

> … daemon serves only its beacon and log) | | `mdj_jogrec.py`

reads the jog recorder's file (test player 6a, FINDINGS Addendum 78 §2; `player/src/mdj_jogrec.h`): `: > /tmp/mdj_jogrec` on the unit starts
a recording, removing it stops it (since DECISIONS Q211, FINDINGS Addendum 85 §12, also at the first look with a track above 48 kHz loaded,
since DECISIONS Q220, FINDINGS Addendum 86 §13, above 44.1 kHz: the recorder pauses, said once in the log, until the track is 44.1 kHz or
below or none is loaded) and the player writes `/tmp/mdj_jogrec.bin` (RAM), which `mdj_net.py get` fetches; this prints its header, the
reads, how far apart the jog's counts came while it turned, the touch line and the deck's state as it changed (`--state`; since test player
6b, FINDINGS Addendum 79 §1, with the nudge's level), and `--csv OUT` writes every record.

> … writes every record. Reads the file only | | `mdj_framerec.py`

reads the per-frame record's file (test player 6f, FINDINGS Addendum 85; `player/src/mdj_framerec.h`; DECISIONS Q200, Q203): `: >
/tmp/mdj_framerec` on the unit starts a recording, removing it stops it (since DECISIONS Q211, FINDINGS Addendum 85 §12, also at the first
look with a track above 48 kHz loaded, since DECISIONS Q220, FINDINGS Addendum 86 §13, above 44.1 kHz: the recorder pauses, said once in the
log, until the track is 44.1 kHz or below or none is loaded) and the player writes `/tmp/mdj_framerec.bin` (RAM), which `mdj_net.py get`
fetches; this prints the frames under each urgency rule and, for each far jump, its frames in the first 2 s and 6 s, those over 50, 100 and
200 ms, the longest and what overlapped each slow frame (the decoder, the stick's reads, the renders, the platter); `--seconds` the threads'
once-a-second counts, `--csv OUT` every frame.

Reads the file only Since test player 6f's check (Addendum 85 §11, its low 3) the frames under each urgency rule come with the window's
underruns under it, so a smoother rule's dropouts show beside its frames. Since test player 6f2 (FINDINGS Addendum 86) also the renders the
silent stop held silent (under each rule and in a slow frame; the CSV's last column), and `--seconds` the 1 ms reader's and the audio
thread's own switches and share of the CPU when the file has them (a file of 6f's has neither; a thread whose counts went back, as a new
decoder thread's do, named so, its counts from 0); the urgency letter 'U' among the rules. A recording paused by a track above 44.1 kHz
(Q211, Q220) writes its file at the pause, and the next recording's stop writes the same path again: fetch the file after any `stopped` line
(6f's second check, its low 1).

> … line (6f's second check, its low 1). | | `shparse_check.py`

every shell script in the project parses with the gate machine's shells (DECISIONS Q68 (1); FINDINGS Addendum 82 §16): a `*.sh` file or one
whose first line names sh, bash, dash or ash; bash ones under `bash -n`, the rest, the two rc.local blocks included, under `dash -n`; with
`--busybox STOCK_ROOT` the boot path's four scripts also under the stock BusyBox 1.15 ash, under qemu-arm (it refuses `$(( ))`, which dash
takes); `--selftest` plants 7 broken scripts (the A58 apostrophe among them), each refused by the shell its rule names, and 3 clean ones;
`verify.sh` pins the scripts it finds, 38 (26 under `bash -n`, 12 under `dash -n`; on the public copy, told by `release/check_pins.py`'s
marks, 34: 20 and 11, `maint/`'s four bash scripts not in it, since release A60, FINDINGS Addendum 87 §8), so a walk that stopped finding
one fails (Fable's second opinion on A59, FINDINGS Addendum 82 §26); not seen, as its docstring lists: a script without `.sh` that names its
shell another way (`#!/usr/bin/env -S bash`, `#!/bin/busybox sh`) or names a shell it does not list, a link, a here-document left open,
shell code inside a string that runs later.

> … refused, faults in names, texts and places | | `vm_quiet_check.py`

on the gate VM, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165; `tools/gatevm/README.md`): `verify.sh` holds the VM's
lock (`/var/lib/mdj-vm/lock`) from its first lines to its end, where it is installed, and runs this check right after taking it (exit 75:
refused, no leg run) and again as its last leg. It refuses where the lock is installed but this run does not hold it as the gate (a
descriptor holding it and `VM_EXCLUSIVE_HELD=gate`; the variable alone exempts nothing, and the check never takes the lock), where it is
installed but its file is missing, while an extra lock (`MDJ_VM_EXTRA_LOCK`, for the leg that runs `verify.sh` itself; it only adds a
refusal) is held, where one of the four entry scripts of the emulator's clone (`cdj/cdj-nxs2` of a home folder) does not carry the line
`tools/gatevm/patch_emulator.sh` puts as its line 2, or another of its lines names `vm-exclusive` (the line is kept here, `ENTRY_LINE`), and
while a process of the emulator or its build runs: its program or working folder in `cdj`, `qemu-build*`, `c14gen`, `build/c6x` or
`.local/share/CDJ-Emulator` of a home folder (a shell or editor sitting there counts; a command that only names them does not). `--processes
emulator\|gate` for `vm-exclusive`; `--entry-line` and `--entry-check DIR` for `patch_emulator.sh`; `--ancestor-holds cdj` for `vm-exclusive
--holds cdj` (an entry script started through Python's `subprocess` goes on while the process it descends from holds the lock as cdj); its
selftest: 254 cases, counted as they run (253 when not root): the matching of programs and folders, on every program-and-folder pair the
emulator's build started on the gate VM (2026-11-26), its two decks and its run-time folders, each in /home/* and in /root, and on folders
and programs that are not the emulator's; the gate side's matching; the reading of /proc, on a fake one (a process whose program cannot be
read seen by its folder, one whose folder cannot be read by its program, one with neither, this process's own, and an entry that is not a
process left out); planted processes in a private footprint that no real check sees (one in each folder of that build, the two decks by
their program, the DSP library's, the JIT cache's and the data folders, another user's deck when root, a command that only names them, a
gate run, also with an option before its script); the emulator's entry scripts, on private clones (passed with all four carrying the line;
refused, naming the script: the line missing, on line 3, with a trailing space or CRLF line ends, the first form left in beside it, plain or
with the comment the gate VM's copy had, that commented form alone, another line naming vm-exclusive, no shebang, a script missing, a
directory or a fifo (refused unread, at once), a symbolic link (to a device, to a patched script: not followed), one over 1 MiB; root's
clone, another home's, the second clone of two, a clone that is a dangling link; also through main()); the lock: held only through a
descriptor that holds it and VM_EXCLUSIVE_HELD=gate (refused: the variable alone, the other side's label, a descriptor of another file or of
the lock another holds, a descriptor of the lock let go, which the check does not take again, a lock that is a dangling link or cannot be
opened; never released), not installed, misconfigured, the extra lock (held, missing, never instead of the real one), MDJ_VM_LOCK ignored, a
development run's environment (MDJ_DEV=1, MDJ_CLEAR, MDJ_REAL) still looked at; the ancestor test of vm-exclusive --holds cdj, on a fake
/proc (the nearest ancestor holding the lock file's flock exclusive through an open file of its own and started with VM_EXCLUSIVE_HELD=cdj:
seen two up, past one that cannot be read, past names that hold ') S 1 ('; not taken for one: without the caller's label cdj or a lock file,
a shared flock, a POSIX lock, the lock file open but not held, another file's flock, a holder started as the gate, without the label or with
gate first, a gate holder below a cdj one) and live through a Python hop that closes descriptor 9 (a launcher holding the lock: seen; one
with it open while another holds it: not); main()'s exit codes in every mode (--ancestor-holds cdj 1 with no ancestor holding), also through
the command line (a refusal there for the extra lock, or on the gate VM for its own lock first); verify.sh's own lock block and its reading
of the check, on a private lock (taken exclusive for the whole run and recorded, reused from vm-exclusive gate; refused when held, when
handed down by the other side, when the check refuses or fails); verify.sh's last leg (once in §10, before its verdict: this check, a FAIL
when it refuses) and its leg for the installed copies (a pass when not installed or equal, a FAIL when a copy differs or is missing), each
run through verify.sh's own chk; nothing left running. Not pinned: the real paths, /var/lib/mdj-vm and /usr/local/lib/mdj-vm, beyond
verify.sh naming the same lock (only the gate VM has them; tools/gatevm/test_gatevm.py, which install.sh and a §0 leg run, holds
vm-exclusive.sh and this check to them); the messages' wording, but for the reasons some cases name; the device in the lock's identity (no
file of another device with the lock's inode number is planted); the ancestor test's limit of 64 ancestors; vm-exclusive.sh, install.sh and
patch_emulator.sh (test_gatevm.py again); as a user, the check seeing other users' processes (no process of another user can be planted).

> … process of another user can be planted). | | `gatevm/`

the gate VM's one exclusive lock, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165), with `vm_quiet_check.py` above
(`gatevm/README.md`): `vm-exclusive.sh` (installed as `/usr/local/bin/vm-exclusive`: `vm-exclusive gate\|cdj COMMAND` runs a command holding
the lock, `--holds` tells whether the caller holds it), `install.sh` (sets it up on the gate VM, root-owned, after the tests; `verify.sh` §0
requires the installed copies of `vm-exclusive.sh` and `vm_quiet_check.py` to equal the tree's), `patch_emulator.sh` (makes the emulator's
four entry scripts take the lock, with the line kept in `vm_quiet_check.py`; `--check`), `test_gatevm.py` (the three on temporary copies and
`verify.sh`'s lock end to end: 76 cases as root, 70 as a user, run by `install.sh` and a `verify.sh` §0 leg). Part of the gate, so in the
public copy too: until release A60 they were `maint/gatevm/`, which the public copy leaves out (DECISIONS Q227; FINDINGS Addendum 87 §7).
Gate checkers (HANDOVER.md §7)

## History

`docs/FINDINGS.md` is the log of how every fact was established, Addendum by Addendum (Addenda 1–57 in `docs/FINDINGS-archive.md` since
2026-11-15). Addendum 45 covers this restructure: the old-to-new path map, what was removed and why (all of it is still in the
`mdj900-re.zip` it was made from), the checks added, the four rounds of independent review and what each one changed. Addendum 46 adds the
real tracks, so every leg runs, and says which of the bugs fixed in Addendum 45 could have led to a brick. Addendum 47 is the full soak.
Addendum 48 decodes the fuse words from the reference manual, and fences off a second way to blow a fuse, through the stock kernel. Addendum
49 is six independent reviews of the whole flow: step G shelved, the serial header (F) before any boot-owning player image, the gate
tightened. Addendum 50 is the add-on image: the player and the LAN shell opt-in per stick on a stock boot path, three more independent
reviews, v2 re-pointed. Addendum 51 is the MDJ-900 pass: every MDJ has four hot cue buttons (a bank reaches E–H), the audio thread renders
one period instead of 90 ms ahead, the buffer is a setting that tunes itself on xruns, rewind-on-jump behind a setting, a latency probe in
the log; only the add-on image's hash moved. Addendum 52 is the scratch pass the sim could prove without a unit: a measured
position-tracking scratch model (3.8 % slow-drag jitter instead of 14 % on a 2048-tick platter, no drift), anti-aliasing sinc banks above
1.25x, SLIP PAUSE, and an independent review whose six findings (REV, short loops and slip returns under the hand among them) are fixed and
pinned in `deck_test`. Addendum 53 is the pro-feature pass: BEAT SYNC / MASTER between two players over the LINK port (beacons, an election,
the handover, a phase catch and PLAY in phase), playing from the other player's stick through a read-only file service (byte-identical to a
local load in the sim), KEY SHIFT and KEY SYNC on the existing stretcher, rekordbox's active loops, memory-cue names and the beat countdown
— and `tools/mdj_link_peer.py`, so a laptop can play the other player while unit A is still stock; its independent review found the file
service serving the stick root (where `MDJ_NET` keeps the LAN shell's token), a tempo lurch on the handover, an aligned start off by the
stretcher's look-ahead and a LINK browse that blocked the main loop, and a second review of those fixes found a hand-over that could hang on
a trickling peer, an uncapped RAM copy of the peer's library and a leak on an export with no tracks, its third look a partial library that
got cached, and its fourth an on-air tempo step when master moved to the other deck — all fixed and pinned in the tests. Addendum 54
measures whether it all fits the unit: exact ARM instruction counts for every path and format (MP3, FLAC 16/24-bit up to 192 kHz, WAV,
AIFF), the RAM with every page locked as the device locks it, and the real depth of every thread's stack. The CPU fits with room to spare;
the RAM fits after three fixes — the MP3 frame index was allocated for the worst case (24 MB for a 60-minute mix, all of it locked), every
thread had an 8 MiB stack (16 MiB of them pinned at start-up), and hi-res tracks with MASTER TEMPO or KEY SHIFT played up to 2× fast — and
source rates stop at 192 kHz. Addendum 55 moves BEAT SYNC and MASTER onto **Pro DJ Link**, the protocol of Pioneer DJ / AlphaTheta players
and mixers, so an MDJ shares one tempo master with CDJs and DJMs: it claims a player number, sends a CDJ's status and its beat packets at
the moment each beat is heard (a small thread; kernel receive times for what arrives), and hands master over the protocol's way. Its codec
rebuilds every packet of Deep Symmetry's CDJ-2000nexus and DJM-2000nexus captures byte for byte and replays their master handoffs as the
real CDJ did, and a CDJ stand-in on a network of two namespaces (`tools/mdj_prolink_peer.py`) sees the player's beats within ~1 ms of its
own. The library's tables now grow to the export instead of their caps (2.5 MB → 0.4 MB for the real stick), which brings a LINK session's
locked RAM from 18.6 to 14.6 MB. Its independent review found a crash on BROWSE in an empty playlist view, an on-air tempo jump when a
master stalls in a track load, a peer table that dropped the master on a crowded network, beat packets inside loops naming a beat never
reached, a claim that could share a player number, and — the deepest — the DAC placed a period early, which between two MDJs cancels and
against a CDJ would not: the audio thread now publishes where the DAC is (the output clock), the sim plays behind a buffer, and BRINGUP §6b
measures the last unknown against a real CDJ. The first full gate run then found both images too big for the kernel's initramfs slot —
libmad's 32 KB requantization table is now computed at start-up, bit for bit the shipped one — and the ARMv5 builds' `__sync` helpers, which
the new atomics call (and the C library's malloc lock has all along), were never atomic: the player now links helpers built on the kernel's
own compare-and-swap. A second review found the first beat of an auto loop never sent on the unit, a beat cancelled in the millisecond
before it was due, short loops sending their beat 3/4 of a beat apart, and the real-time audio thread calling malloc (a spin lock in zig's C
library) — all fixed, each with a test that fails without the fix. `logs/` holds the `verify.sh` runs of the tree as uploaded, as
restructured (Addenda 45 and 46), after the soak (47), with the fuse decode (48), after the brick review (49), and as released: the current
release (`verify_addon.txt`) and Addendum 55 (`verify_run10.txt`, run #10); `verify_run11.txt` and `verify_run12.txt` (runs #11 and #12) are
the release runs of the handover tree, which failed only Pro DJ Link network sessions, on beat packets the player never sent (Addendum 56
§5). Addendum 56 is the handover (`HANDOVER.md`, `AGENTS.md`, `release/`) and two decisions: AlphaTheta's new OneLibrary is not read on the
unit (rekordbox still writes the Device Library beside it; unlocking it would cost the ARM926 at least 17 s a stick), and sharing media with
CDJs waits for AlphaTheta's fix of the Pro DJ Link file service it warned about in August 2026. Addendum 57 took the stock firmware and the
export apart again, independently: no path to a brick but two by hand, each closed by a BRINGUP rule, and three faults of the player (the
buttons, the panel after a takeover, lost playlist entries) that put stage 3 on hold. Addendum 58 is the fix release for them and for the
skipped beat, with nine independent reviews whose findings are fixed, each with a test that fails without the fix, documented or answered,
but three on R3 that Sander deferred to a later addendum; after the seventh, Sander had the sixth round's change to the beat rule reverted,
after the eighth the settings path tells the owner when a write cannot be done, the first unit's report and the ninth review changed the
instrumentation image's logger and probe and the report checker, and Sander's decisions of 2026-11-14 the boot checker's keep-alive walk and
fallback-log line; released with run #16.

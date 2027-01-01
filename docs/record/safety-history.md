# How the no-brick rules came about

The part of `docs/SAFETY.md` that told how each rule came to say what it says, which review asked for it, and what its checks tried, count by
count. It stood between the rules until release A65 and was moved here word for word, in the same order and under the same rule numbers. A line
that begins with "> …" repeats the words that stood before a piece, and still stand in `docs/SAFETY.md`. Nothing here is a rule: what holds is
in `docs/SAFETY.md`, and what a check proves today is in `docs/gate-checks.md` under the check's name.

# No-brick rules (SAFETY.md)

**Status: v2** (2026-10-17, with the add-on image of Addendum 50; Addenda 51 to 54 changed only the player inside it — no boot-path, flash
or persistent-state file moved; Addendum 53 adds rule D6 for the player's use of the LINK port, Addendum 54 rewrites D4 around the locked
RAM footprint, Addendum 55 adds rule D7 for Pro DJ Link and lowers D4's figures (the library's tables sized to the export), and the add-on
hash in §4 is new; Addendum 57, an independent reverse engineering of the stock firmware, corrects B3, C2 and C5 and adds to A3, C1, D1, D7,
E1, E2, E3, F1, §4 step 4 and §5: D1's never-blank and disarm and the E3/F1 update rule are new requirements, and C1 and D1 record
violations of the current build; Addendum 58, the fix release, reviewed nine times, then narrowly (the ninth's fixes and the checker change
of 2026-11-14, on 2026-11-14) and in a tiny review, and released, changes B1, B3, B5, C1 (no global sync, the device guard, R3's and R8's
widening, the scope of `mdj_netd`'s options), C3, C5, D1, D3 (since its sixth review the diagnostics' folders too), D4, D5, E1, E2, E3, §2,
§4 and §5 to match its code; B1, C3 and §4 by its §18 alone: the static rules' mutations, the six clock registers, and §4's step 1 and G1;
since its ninth review B1 and C3 give the static rules' three regutil rules and 37 mutations, B3 and B5 the fallback log's two swap cases,
known limits Sander accepted on 2026-11-13 and 2026-11-14, C1 the logger's reads, D3 a write-protected stick's EACCES, the read-only toast's
two arms and the settings path's two known limits, D5 the deck lock's and its leg's scope (those three limits deferred by Sander that day to
the next add-on release, player-1 again on 2026-11-14 at its verifier's figure), and §4 step 1 the update file's name; Addendum 74, the
third test player (a development build, not in an image), adds D8 for the panel driver's buffer and changes C1 (the device guard: mxs_viim,
and fb0 never that driver's node), C4 (mxs_viim, a third route to the fuse controller's registers), C5 (its flip is not a keyb ioctl) and D1
(no pan in the two buffers); Addendum 75, the fourth test player (a development build, not in an image), changes D7's text and checks (the
beat thread waits in select: the box's kernel has no ppoll; the syscall audit's table less the 30 calls that kernel leaves empty); Addendum
76's Build B, the fifth test player's screen (a development build, not in an image), adds to D8 the stock kernel's wait for the panel's
refresh, made only at the start to measure it (DECISIONS Q130), with its R9 pins and checks; Addendum 77, test player 5.1 (a development
build, not in an image), changes D8's rule for taking that measurement to Sander's of 2026-11-22 (DECISIONS Q136) and its checks; Addendum
84, test player 6e (a development build, not in an image), adds to D8 the wait made again while no track plays when the start's measurement
was refused (Sander's decision of 2026-12-01, DECISIONS Q202, which changes Q130's "If the measurement fails, it keeps the 40 ms"), with its
R9 pin and checks, and, since the independent check's fixes, only in the first 5 minutes (his decision of 2026-12-03, DECISIONS Q205), D8's
worst case (an interrupt that cannot be cleared) now able to come then too; Addendum 100, test player 6l (in release A64 since: Addendum
106), changes D5's and D7's text on the Pro DJ Link beat thread, which runs before the main loop now (SCHED_FIFO 45), reviewed with the rest
of it (Addendum 100 §16); and since his decisions of 2026-11-14 E3 names the check behind "never signals pid 1", the keep-alive walk's pid-1
guard, and B3 the boot emulator's checks of it and of the fallback log's append status; and since the narrow review B3 and E3 give [37m]'s
stand-ins, which each log the takeover's TERM, B5 boot-2's first case as the question put it to Sander, C1 the logger's `drop_caches`
writes, C3 what its static rules leave unpinned, and D5 player-1's stall at the figure he kept it at; Addendum 78, test player 6a, a
development build not in an image, adds to D4 the jog recorder's block and the hi-res cue pre-rolls and to D5 its 1 ms reader, a second
real-time thread, with the guard that keeps it from waiting for the deck lock, DECISIONS Q157; Addendum 82, the A59 release candidate, adds
to D5 that the audio thread never prints, its lines handed to the main loop, and to D6 the player's read-only interface queries, and its
second step (§10-§11) turns two known limits into rules: in D5 no thread allocates or frees while it holds the deck lock (player-1), in D3 a
FAT the kernel set read-only is not written again and a replace not known to be on the stick is a failed try (stick-1, stick-2); Addendum
85, test player 6f (a development build, not in an image), adds to D4 the 4 s kept before the CUE point and each hot cue, the per-frame
record, the two recorders never recording at once and neither above 48 kHz (DECISIONS Q211), and to D8 that no refresh set is judged after
its 5 minutes; Addendum 86, test player 6f2 (a development build, not in an image), adds to D4 the 1 s kept from the CUE point and each hot
cue (DECISIONS Q217, Q218) and no recording above 44.1 kHz (Q220), and to D5 the silent stop in the audio thread's render and the audio
thread's and the 1 ms reader's own counts once a second, and since its check (its low L1, Addendum 86 §14) that the decoder frees a cue
slot's buffer the audio thread reads without a lock, safe only with that thread SCHED_FIFO on the one core; Addendum 99, release A63's first
step, adds to D4 the loader thread of test player 6k, a fifth, and its sample rate read over LINK beside the old track's decoder).

## 2. The ways back

> … of ours — the stock keep-alive is baked unchanged (E3)

97 checks under the box's BusyBox (91 before Sander's decisions of 2026-11-14, 83 before Addendum 58's seventh review, 79 before its sixth,
78 before its fourth, 76 before its second, 67 before its first, 64 before Addendum 58), a 240-boot soak once (240/240, Addendum 42) and 24
soak boots in every gate run, none of them in add-on mode (Addendum 58 review F31), `test_addon.sh`.

On-unit dry run pending

> … clears the bit, since nothing else in 6.10 clears it

**unknown**. Updates never write it

> … whether the MDJ's power button can do that is unknown)

**unknown**. v2 reads the fuse words and `tools/mdj_report_check.py` decodes them (gate item G2, Addendum 48).

## 3. The rules

### B. Boot scripts: the rc.local block, the checker, the wrapper

#### B3

> … fallback for no match of init's: Addendum 58's fourth review).

Since Addendum 58 they also cover a `cdmp_next` deaf to SIGTERM killed after `MDJ_TERM_GRACE`, and the update guard before every kill, the
SIGKILL included. No kill happens while `kobs-ng` runs, or while the kernel log's last FB00 line is FB00(1): at the takeover's start, once
the keep-alive is stopped, with kobs-ng never started or already ended, and after an earlier update whose FB00(1) line has left the ring. A
completed update does not block the takeover. The update path leaves `/tmp/0` mounted and drops the RAM player. A real fork of a
stock-shaped keep-alive listed before it, with an update starting at the guard's first read, ends with one cdmp_next and one keep-alive
loop, and the guard's `dmesg` must be plain (Addendum 58's second and third reviews). Since its sixth review: the fallback log written after
a crash loop whose player left the stick mounted read-only (boot-1), the takeover at the shipped `MDJ_TERM_GRACE` (8 s) inside the 20 s
deadline (boot-3), and the keep-alive told from its fork when their names have blanks (critic-2). Since its seventh: the fallback log
appended, never rewritten, nothing at its 1 MiB cap, and nothing written (no read-write mount at all) to a stick with `MDJ_READONLY*` seen
at the boot's peek, swapped in later or on another stick examined ([38]–[38f], boot-1; two swap cases are known limits Sander accepted, one
on 2026-11-13 and the second, unreachable by its verifier's measure, on 2026-11-14: B5); [38]'s precondition read from the trace (boot-2); a
fork whose name holds `) ` ([40c], boot-3). Since Sander's decisions of 2026-11-14: pid 1, a stand-in init with the keep-alive's string in
its argv, listed by the fallback alone before a late keep-alive and beside a decoy after it, never signalled, while the keep-alive,
cdmp_next and the decoy each get the takeover's TERM ([37m], the eighth review's boot-6, the TERM lines since the narrow review's boot-1:
E3); a failed append silent on the console and logged as "could not append", the `MDJ` folder gone at the read-write mount ([38g]) or every
write failing on a full stick ([38h]), and an append made before any player log exists logged as appended ([38d]; its boot-1).

#### B5

> … wrapper and the add-on block run no `sync` at all.

The checker's one, after `MDJ/last_fallback.log`, went in the review of Addendum 58: the peek's unmount writes the log.

A read-only mount of the stick that a crashed player left on `/tmp/0` is detached first (`umount -l`): the kernel keeps one superblock per
device and refuses the peek's read-write mount beside it (EBUSY), so until Addendum 58's sixth review (boot-1) the log was lost after a
crash loop or a watchdog give-up, not delayed as this rule said (`checker_test.sh` [38], whose mount stub refuses the same way).

### C. Persistent state: NAND, ROM bits, fuses

#### C1

> … write to root from the `rm`/`mkdir` rule: the fifth review).

The content of a quoted string stays visible, so a bin-write built in a string and then run — piped to a shell, written to a file and
sourced, a `say() { sh -c "$*"; }` — is seen as the command it is (the fourth round blanked a message's text "where it cannot run", which
the fifth review showed could not be judged soundly line by line and loosened the gate; the blanking is gone).

- The Addendum 55 build breaks this in a takeover (Addendum 57): the stock app's settings UBIFS is often still mounted, and every player
  `sync()` then makes UBIFS commit on mtd1 — the stock filesystem's own data, never the boot area, but unbounded (phantom key presses mark
  the settings dirty again and again), unlike the logger's syncs, which B5 bounds (the boot scripts have none since the review of Addendum
  58). That is one reason stage 3 was on hold (Addendum 57).

> … makes, the stick-writing sessions included since the second review (T1).

`--selftest` plants 209 violations (145 before Addendum 74, which added 27 for D8 and three for mxs_viim, C4; 175 before test player 5,
whose 19 are D8's refresh wait; 194 before Fable's second opinion on A59, whose 11 are the device numbers of C1, C4 and D8 read as the code
reads them, FINDINGS Addendum 82 §26; 205 before test player 6e, whose 4 are D8's retry pass, FINDINGS Addendum 84) and requires 6 harmless
lines unflagged: the independent reviews' sets, the add-on block, and the checker's pinned `updating()` line with anything changed.

The review of Addendum 58 and its check added these: a `pidof` function and alias; a `[` function in the wrapper; a `pidof` function in the
logger; an `eval`, a `trap`, a `.` and a `source` in the boot scripts; a PATH of the checker's own; a sync in each boot script;
`system("sync")`; an `execl` of `/bin/sync`; `"busybox sync"` and `"sh -c 'sync'"` as constants; sync through a function pointer (also after
a `'"'` char literal) and through a macro; `syscall(0x24)`; `syscall(36+0)`; and a syscall split over two lines. The second check of the
fixes added the sync strings with a redirection and a shell keyword, `*sync`, an escaped `\pidof()`, `command .` and a `P\ATH=`; the second
review a `dmesg -c`, an `ln` onto `/sbin/pidof`, a `cp` onto `/usr/bin/kill` and an `echo … > /bin/pidof` in the add-on block; the third
review `cp … /sbin`, a quoted `"/sbin/pidof"`, `/bin/cp`, `cp -t /sbin`, `rm -f /sbin/pidof`, `mkfifo /usr/bin/pidof`, `dmesg 2>/dev/null
-c`, `/bin/dmesg -c` and a `dmesg -c` in the logger; the fourth review an `mv` out of `/sbin`, a relative `sbin/pidof`, `/usr/./bin/kill`,
`cp -a DIR/. /`, and a bin-write built in a string and run (a `$(…)` and a backquote in it, piped to `sh`, written to a script by a
redirection or through `>&3`); the fifth a group piped to a shell, and `cp … /sbin/..` and `rm -rf /sbin/..` (a trailing `/..`, caught as an
argument in `/sbin`); Addendum 58 §18's fourth round, in the logger, a cpufreq write, a write through `kparams.txt`'s loop variable and a
clock register's `rr` call in regutil's two-argument write form (refused as a form: `rr()` passes only the address, so that line reads; "a
clock register written" until the ninth review's gate-3).

#### C2

> … with 1 sets PERSISTENT0 bit 19 through its SET register.

The stock kernel's own `mxs_codec_dac_enable` writes the same bit on every boot, and the stock app sends the same ioctl, so the persistent
state after our player is a stock boot's (Addendum 57; the text before said PERSISTENT0–5 were never written, which was not true of this
ioctl).

### D. The player process

#### D1

- **Checked by:** `ledproto_test.c`, `single_open_test.sh`, `brick_audit.py` R5 (FBIOBLANK and TIOCLINUX are not in its ioctl allowlist) and
  R7 (no write to `/sys/class/graphics/fb0/blank`); the disarm and the pan: `display_safety_test.c` (Addendum 58; [1] the open pans nothing
  and `mdj_fb_pan0` pans once, [2] only a terminal gets the escapes) and `tests/devstart_test.py` [1]–[4] (the escapes before the stick, the
  pan only after the start hand-over check: neither a crash in the stick's parse nor an `MDJ_STOCK` start pans; [8]: in the two buffers no
  pan at all); no escape when fb0 does not open: the fail-fast leg and `single_open_test.sh` give `--tty0` a file and a pty they own and
  require them untouched (Addendum 58's sixth review, input-2: they ran with the host's own `/dev/tty0`, where a build without the fb0
  condition would have written the escapes unseen).

#### D3

> … pass before), and the diag stops, the stick remounted read-only.

Since the eighth review's stick-1, stick-2 and stick-3 the owner is told: **any** failed settings write counts towards those same three
tries — the read-write remount failing (on the unit's kernel a write-protected stick's fails EACCES: the ninth review's stick-3; this said
the write itself was the only way such a stick that already holds `MDJ/` shows itself, which was so before the eighth round's fix), `MDJ/`
not durable, or the write itself failing once `MDJ/` is durable — each try logged and the third toasted ("USB READ-ONLY: SETTINGS NOT SAVED"
when the remount failed or the errno is EROFS, "USB WRITE ERROR: SETTINGS NOT SAVED" otherwise), once a mount, with the change left pending
instead of dropped; any mount or remount re-arms the three — not a re-insert whose library does not load, where nothing is tried again until
it loads (inert: `app_settings_flush` returns at its guard, so nothing is written, tried or logged; FINDINGS Addendum 58 §1.2's "Left"); and
the diagnostics' failed `mkdir` and failed durability are drawn on the screen for 5 s, as the no-`PIONEER/` refusal is.

#### D4

For a moment at load also the check that a write-back would change nothing it holds (Addendum 58's second review S6; since release A64 it
compares piece by piece and holds no copy, so what follows is the past's): the DAT and the EXT held at once with the rewrite of one of them,
about 1.7 MB more per hour of track at most (the EXT is ~460 B a second), freed before the track plays (the third review's stick-10).

> … when it is idle and freed when the point goes.

Measured with the CUE point and all eight hot cues set and every part built (the 32-bit sim, every page written; the container's memlock
limit left no room to lock them): **+6,244 kB** on a 44.1 kHz track and **+6,792 kB** at 48, 96 and 192 kHz (rss 18,704, 20,236, 21,172 and
23,008 kB against test player 6e's 12,460, 13,444, 14,380 and 16,220 kB); the gate's real-track sessions, whose tracks hold two hot cues
each: the BEAT SYNC session +1,436 kB, the LINK session +784 kB (the same builds, 6e's and 6f's).

> … to six more 1 s parts, its review's low L1).

Measured as 6f's were (the CUE point and all eight hot cues set, every part built; the 32-bit sim, unlocked, every page written): **+716
kB** at 44.1 kHz and **+752 kB** at 48 kHz against 6f (rss 19,424 and 20,992 kB against 18,708 and 20,240; the 2 s store +2,264 and +2,440),
unchanged at 96 and 192 kHz (21,168 and 23,008 kB). The gate's two real-track RAM sessions, unlocked (the CUE point and two hot cues in
each; three runs each): **+244 kB** (BEAT SYNC, 14,304 → 14,548 kB) and **+244 kB** (LINK, 14,076 → 14,320 kB); the 2 s store gave +758 and
+760. On the gate VM, locked, 6f measured 14,772 and 15,268 kB at their peaks, and 6f2's development run there (2026-12-06;
`work/tp6f2/patches/dev_tp6f2_gate.txt`) **measured 15,016 kB of the BEAT SYNC leg's 15,360 (344 kB spare) and 15,524 kB of the LINK leg's
16,384 (860 kB spare)**, as expected (15,016 and 15,512; the 2 s store about 15,536: over, which Q218 answered). Release A60's fourth step
adds a word and a function to the player (its review's lows L1 and L2), nothing that holds memory.

**The worst case until release A63, in MiB, counted once; since release A64 the player adds it up itself, above** (the check found the old
count mixing MB with MiB and holding the LINK session's own two hot cues twice): the LINK session at the gate's bound, 16 MiB (16,384 kB; it
holds its track's window and its own two hot cues' parts, +784 kB; 6e measured 14,632 kB locked, 6f about 15,416); the other seven of the
CUE point and eight hot cues, each 708,608 B before the point and 98,304 B from it at 44.1 kHz (5.39 MiB); the other player's library copy
in `/tmp` while its parse runs (at most 8 MiB, `MDJ_LINK_PDB_MAX`; removed when the parse ends); the recorders, 3.5 MiB. On a hi-res track
the window (up to 0.89 MiB more than a 44.1 kHz track's), the parts from the point on (each 106,496 / 212,992 / 421,888 B at 48 / 96 / 192
kHz) and the before parts (770,048 B each) grow. Of ~35 MiB, for the seconds a LINK library loads while every hot cue and the CUE point are
set (arithmetic from the code's sizes and the gate's bound, not measured):

| the track | 44.1 kHz | 48 kHz | 96 kHz | 192 kHz |
|---|---|---|---|---|
| without a recorder (no ring, no file) | 29.4 | 30.9 | 31.8 | 33.6 |
| with a recorder (3.5 MiB) | 32.9 | 34.4 | 35.3: over | 37.1: over |
| since Q211 | **32.9** (2.1 to spare; 1.6 before the guard) | **34.4** (0.6 to spare) | **31.8** (paused); 33.8 with both recorders' files left in `/tmp` | **33.6** (paused); 34.1 / 35.1 / 35.6 with the per-frame record's / the jog recorder's / both files left in `/tmp` |
| since Q218 and Q220 (test player 6f2) | **33.6** (1.4 to spare); 30.1 without | **31.6** (paused, Q220); 33.6 with both files left | **31.8** (paused); 33.8 with both files left | **33.6** (paused); 34.1 / 35.1 / 35.6 with the per-frame record's / the jog recorder's / both files left |

> … 0.5 MiB the per-frame record's, 1.5 MiB the jog recorder's.

At 192 kHz that is within the budget with the per-frame record's file (34.1: the coming session's recorder), at it with the jog recorder's
(35.1) and **over by about 0.6 MiB with both (35.6) unless they are removed** once fetched (`rm /tmp/mdj_jogrec.bin /tmp/mdj_framerec.bin`):
Sander's decision of 2026-12-07 (DECISIONS Q229): Claude deletes both right after each fetch, as its session rule (FINDINGS Addendum 85
§12).

For at most one look after such a track loads, a recording under way still holds its ring or block: the track's window and its parts from
the point on are there, no before part yet (the decoder builds those only when idle, after the window's whole ahead and every part from the
point on; AUTO CUE's scan at the load runs before the cue points are registered), about 30.5 MiB at 192 kHz.

**Since test player 6f2** (FINDINGS Addendum 86 §2, §11-§13; the same count, the LINK session's own two hot cues' growth included). As first
built, its parts from the point on at 2 s gave at 44.1 kHz 31.6 MiB without a recorder and 35.1 with one, at 48 kHz 33.3 and 36.8: over
(Q218 and Q220 answered it). **Since DECISIONS Q218 (the 1 s store) and Q220 (no recording above 44.1 kHz)**: at 44.1 kHz **30.1 MiB without
a recorder, 33.6 with one (1.4 to spare)**; at 48 kHz **31.6, the recorders paused** (32.1 / 33.1 / 33.6 with the per-frame record's / the
jog recorder's / both files of earlier recordings left in `/tmp`); at 88.2 and 96 kHz 31.6 and 31.8 (33.6 and 33.8 with both files left); at
176.4 and 192 kHz unchanged, 33.3 and 33.6 (with the jog recorder's file left 34.8 and 35.1, with both 35.3 and 35.6: the files left above,
removed after each fetch: Q229). For at most one look after a 48 kHz track loads, a recording under way still holds its ring or block, the
new track's before parts not yet built: about 28.5 MiB.

#### D5

> … the sim runs the reader's step on the main thread).

The 1 ms reader takes the lock with its own trylock (`mdj_reader.h`, outside those wrappers), and until 6g's fix round only a lexical leg,
which reads no callee, stood for it (its independent check's L6).

Since then (FINDINGS Addendum 90 §11) it **never prints at all**: a line its thread says through the player's fprintf (`mdj_player.c`'s
`app_fprintf`) is not printed, only counted (no stdio and no system call on that thread), and the main loop says how many (`app_rd_say`);
`rdmain_test` [7] counts every stdio call on the reader's thread at run time — its step, the deck-only keys a feeder made it act on and
their callees, and each deck-only key acted on as the reader acts on one, from four states of the deck — none.

> … decoder that frees — runs inside one of its renders.

Until release A60's fourth step `thread_prio_audio` ignored a refused SCHED_FIFO (the sim, a run without root; the unit's player runs as
root, and the probe's `sched_fifo` line reports what the unit's kernel grants); without it, or on more than one core, a render could read
freed memory (the 1 s part, 176-192 kB, is likely a mapping of its own, unmapped on free: a fault, not stale samples). Before 6f2 a slot's
buffer was never freed while its window lived.

> … the tests leave the word unset and resize as before.

Not covered, as before: the kernel's RT throttle cutting a render short when the real-time threads overrun 950 ms of a second (the audio is
failing then anyway), and more than one core (not this unit's); the deferred free the review offered (a buffer retired until the audio
thread's per-period count has moved) was not built: the room (902 B to spare in the player test image after this step) and the memory a
retired buffer would hold past D4's count weighed against an exposure that only an overrun leaves.

> … (above: the lock tried, never waited for; DECISIONS Q157) stays.

**Checked by:** `tests/lockalloc_test.c` (`verify.sh`, after §9: the player with its deck lock and its allocator calls counted per thread,
the paths one by one and whole sim sessions, the real stick's LINK, USB and button sessions among them, in the four builds: no allocator
call under the lock); `verify.sh` §5 (no allocator call in `audio_thread`'s own body: the leg is lexical, so an allocating callee would pass
it; a symbol build of the player reaches no allocator from `audio_thread`, the ninth review's player-3); for the reader, the legs after §9
(test player 6a): no allocator, no stdio but the sim's and no `pthread_mutex_lock` in the bodies of `app_rd_step`, `app_reader` and
`mdj_rd_loop`, and no allocator or stdio in `act_key`'s cases for the deck-only keys (lexical as the audio thread's: a callee is not read);
the deck-only list pinned exactly; `MDJ_RD_PRIO` below `MDJ_AUDIO_PRIO`; `reader_test` [10]-[12] (no device call under the lock, the guard
on a stand-in device and driver, also under ThreadSanitizer); `rdmain_test` (the player's own reader thread beside its main loop's
functions, under ThreadSanitizer too; since release A59 no allocator call on the reader's thread, counted at run time; since test player
6g's fix round no stdio call either, [7]); for the audio thread's prints, since release A59, `aulog_test` (the player's own `audio_thread`
on a stand-in PCM: no stdio and no allocator call on its thread, counted at run time; its ring under ThreadSanitizer) and a check of the
source (no stdio print in `audio_thread`'s body, lexical; the routing and the main loop's take); and, on every path of the source, run by a
test or not (release A64, FINDINGS Addendum 101), `clang.audio_thread` (the audio thread and all it calls allocate and print nothing),
`clang.deck_lock` (the deck's pointer read or handed on, and the deck touched, only with the lock held; it does not see a copy of the
pointer that is used after the lock was let go) and `reach.threads` (what both threads can reach, two reviewed lists; and that only the main
loop asks without the lock whether there is a deck).

#### D8

> … whenever it was measured); anything else keeps 40 ms each.

(Test player 5 took a measurement only within 2 % of 6,372 µs times a divider from 2 to 6, its intervals 10-45 ms and at most 3 ms apart,
which refused the first unit's 18.68 ms.)

> … the first failure ending it); each pinned line exactly once.

Its 27 plants among the selftest's 209 (24 caught by R9, 3 by R5), and the 19 of test player 5 for the refresh's wait (12 by R9, 7 by R5): a
second call site and a second call of the wrapper (a wait every frame), a second wrapper, the pinned wrapper and the pinned measurement
repeated, the wait on the keyb descriptor, through `mdj_out_ioctl` and through `syscall()`, its number in hex, in decimal and in the keyb
block, its asserted number edited, the wait sent to the panel driver's node, the wrapper's request made a blank, a blank added beside the
wait on its line, its guard removed, its argument NULL, more than 12 waits, and going on past a failure; and the 4 of test player 6e for a
retry's pass (R9): the pinned pass repeated, made from the player, more than 3 waits a pass, and going on past a failure. The first 27:
twice the length, a length from a variable, an offset, a second mapping of the descriptor, the pinned mapping line repeated, the descriptor
duplicated, a shared mapping of another descriptor, the path from the environment, from an option, pieced together and opened a second time,
the flip's name to the keyb wrapper and on the keyb descriptor, its number on the keyb descriptor and in the keyb block, its define
repointed (R5), the flip sent to fb0's descriptor, a pan of fb0 outside the pinned line and the pan's guard removed, another node made for
the device, the path in a boot script, an mremap, mmap behind a macro alias, the device check loosened (R1's three more, for C4: mxs_viim by
path, its alias, its number). Since Fable's second opinion on A59, five more by R9: a node made for the device by mknod in a boot script, by
`u` with a leading zero in the add-on block and from a C string, and the checker's pinned stock-parity line in another file and with more on
it (and R1's six more, for C1 and C4: mxs_viim's numbers and the MTD major in other C spellings, a char node by `u` and numbers with leading
zeros in a mknod).

`display_safety_test.c` [8]: the node and the LCDIF modelled (the record, NEXT_BUF, the panel latching it at each refresh): the
normalization from all 8 states of record, NEXT_BUF and panel at 4 phases of the refresh, and why each of its steps is needed; 40 frames
each at a 60, 31 and 25 Hz refresh, upright and turned, never drawn into the buffer on show or about to latch, each shown at the next
refresh; the exits (clean with either buffer on show; a crash with fb1 on show, right after a flip, inside the normalization; a crash and
our next start) each followed by a stock app that shows every frame it draws; every refusal leaving the copy as it was; the node and
mxs_viim refused as `--fb`. [9]: drawing turned equals the upright frame turned, and the tint applied as it is written equals the old
read-back, pixel for pixel (random frames, and the overview and the detail view with a loop). `devstart_test.py` [8]: the real player's
start and exit on a stand-in node — never opened at an `MDJ_STOCK` start or a crash in the stick's parse; opened once after the hand-over
check; one flip, at least 100 ms, the one mapping; no pan; the frame drawn into fb1 turned on 0x0d, the very bytes the copy gives; at the
exit copied into fb0 and flipped, the node unmapped and closed; a node with another number refused, with the copy and its pan as before.

Since test player 5, for the refresh's measurement: `display_safety_test.c` [8] and [10] against a model of the stock kernel's wait (the
VSYNC edge, its status latched since boot, the waiter's wake-up): 12 waits on fb0 with a pointer to 0 after the mapping, none in the copy,
none once the main loop runs nor at the hand-back; since test player 5.1 by Sander's rule (DECISIONS Q136): taken at the first unit's 18.68
ms, 19.116, 15, 25, 16.67 and 22 ms, with an edge in the first wait's wake-up and with the waiter 0-0.9 ms late, refused with 40 ms for a
timeout (one wait), a signal, EINVAL, an answer of 0 or 11 (no wait after it), a waiter 0-4 ms late, 14, 26, 12.74, 31.86, 38.23, 8 and 50
ms panels and at the rule's edges; the rule's worst case (2 ms apart, the wake-ups 10 ms later at the second wait than at the twelfth: the
settle 0.2 ms over the true refresh; the same at 3 ms, 0.2 ms short, refused) and 4,000 random measurements; the normalization's starts on a
32 ms panel (refused) and on 18.68 ms (taken); the main loop as it runs at 53.5 and 52.3 Hz and at 15 and 25 ms, the LCDIF latching NEXT_BUF
at the VSYNC edge, 4 lines before or 12 after it: no frame into the buffer on show or about to be latched. `devstart_test.py` [8]: the real
player makes exactly the 12 waits on fb0 with a pointer to 0 between the mapping and its first flip, none in the copy, and one when every
wait times out; it takes the shim's 18.68 ms edges and refuses its 31.86 ms ones (or, on a busy host, finds the waits more than 2 ms apart).
Since test player 6e, `refresh_retry_test.c` (host, ASan+UBSan, 32-bit, ARMv5) against the same model of the wait and of the main loop: no
wait while a track plays or after a transport key since the look before, a set a track interrupts dropped, a PLAY landing during a set's
tenth pass or a CUE tap between two frames too; a pass at most 3 waits, one whole refresh, at most two refreshes + 1 ms + a wake-up, quiet
and busy; ten passes judged by the start's rule, its range and spread on the retry's own path too (a waiter 2-6 ms late refused on every
retry; a latched first wait 1-4 ms late refuses every set, never takes one short); the settle and the gate from the frame after the set is
judged, no frame into the buffer on show or about to be latched; a timeout or an error final at the start and in a pass; since the
independent check's fixes (Q205) no pass begun later than 300 s after the start's measurement, by the loop's time or the clock, then one
line and 40 ms for the run; and a source leg: the main loop's one call, within three lines after its frame's flip, the deck and the
transport keys' count read under its lock and the waits made with it let go.

## 4. The order of flashes (Addendum 43 §4, revised by Addendum 49)

4. **The add-on image** (`mdj_addon.gci`, `5ae3dca4…0d84`, CLEARED; E3, Addendum 50, rebuilt in Addendum 58 and for releases A59, Addendum
   82, A60, Addendum 87, A61, Addendum 92, A62, Addendum 94, A63, Addendum 99, and A64, Addendum 106), in three stages, each with "pull the
   stick and power-cycle" as the way back: first with no marker (a stock unit; the report stick may be in), then `MDJ_NET` with a token (the
   LAN shell beside the running stock app), then `MDJ_PLAYER` on a *copy* of the rekordbox stick (BRINGUP §5), `MDJ_READONLY` first; since
   Addendum 57 it waited for the fix release, Addendum 58.

## 5. Still unknown

- what copy #1 contains, and whether it opens with this chip's key (the stock image carries two key slots: the zero key's and an unknown
  one; the first unit's first report had no copy #1 bytes: Addendum 58 §18);

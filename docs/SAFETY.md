# No-brick rules (SAFETY.md)

**Status: v2** (2026-10-17, with the add-on image of Addendum 50; Addenda 51 to 54 changed only the player inside it — no boot-path, flash or persistent-state file moved; Addendum 53 adds rule D6 for the player's use of the LINK port, Addendum 54 rewrites D4 around the locked RAM footprint, Addendum 55 adds rule D7 for Pro DJ Link and lowers D4's figures (the library's tables sized to the export), and the add-on hash in §4 is new; Addendum 57, an independent reverse engineering of the stock firmware, corrects B3, C2 and C5 and adds to A3, C1, D1, D7, E1, E2, E3, F1, §4 step 4 and §5: D1's never-blank and disarm and the E3/F1 update rule are new requirements, and C1 and D1 record violations of the current build; Addendum 58, the fix release, reviewed nine times, then narrowly (the ninth's fixes and the checker change of 2026-11-14, on 2026-11-14) and in a tiny review, and released, changes B1, B3, B5, C1 (no global sync, the device guard, R3's and R8's widening, the scope of `mdj_netd`'s options), C3, C5, D1, D3 (since its sixth review the diagnostics' folders too), D4, D5, E1, E2, E3, §2, §4 and §5 to match its code; B1, C3 and §4 by its §18 alone: the static rules' mutations, the six clock registers, and §4's step 1 and G1; since its ninth review B1 and C3 give the static rules' three regutil rules and 37 mutations, B3 and B5 the fallback log's two swap cases, known limits Sander accepted on 2026-11-13 and 2026-11-14, C1 the logger's reads, D3 a write-protected stick's EACCES, the read-only toast's two arms and the settings path's two known limits, D5 the deck lock's and its leg's scope (those three limits deferred by Sander that day to the next add-on release, player-1 again on 2026-11-14 at its verifier's figure), and §4 step 1 the update file's name; Addendum 74, the third test player (a development build, not in an image), adds D8 for the
panel driver's buffer and changes C1 (the device guard: mxs_viim, and fb0 never that driver's node), C4 (mxs_viim, a third route to
the fuse controller's registers), C5 (its flip is not a keyb ioctl) and D1 (no pan in the two buffers); Addendum 75, the fourth
test player (a development build, not in an image), changes D7's text and checks (the beat thread waits in select: the box's
kernel has no ppoll; the syscall audit's table less the 30 calls that kernel leaves empty); Addendum 76's Build B, the fifth test player's
screen (a development build, not in an image), adds to D8 the stock kernel's wait for the panel's refresh, made only at the start to
measure it (DECISIONS Q130), with its R9 pins and checks; Addendum 77, test player 5.1 (a development build, not in an image), changes
D8's rule for taking that measurement to Sander's of 2026-11-22 (DECISIONS Q136) and its checks; Addendum 84, test player 6e (a development
build, not in an image), adds to D8 the wait made again while no track plays when the start's measurement was refused (Sander's decision of
2026-12-01, DECISIONS Q202, which changes Q130's "If the measurement fails, it keeps the 40 ms"), with its R9 pin and checks, and, since
the independent check's fixes, only in the first 5 minutes (his decision of 2026-12-03, DECISIONS Q205), D8's worst case (an interrupt
that cannot be cleared) now able to come then too; and since his decisions of 2026-11-14 E3 names the check behind "never signals pid 1", the keep-alive walk's pid-1 guard, and B3 the boot emulator's checks of it and of the fallback log's append status; and since the narrow review B3 and E3 give [37m]'s stand-ins, which each log the takeover's TERM, B5 boot-2's first case as the question put it to Sander, C1 the logger's `drop_caches` writes, C3 what its static rules leave unpinned, and D5 player-1's stall at the figure he kept it at; Addendum 78, test player 6a, a development build not in an image, adds to D4 the jog recorder's block and the hi-res cue pre-rolls and to D5 its 1 ms reader, a second real-time thread, with the guard that keeps it from waiting for the deck lock, DECISIONS Q157; Addendum 82, the A59 release candidate, adds to D5 that the audio thread never prints, its lines handed to the main loop, and to D6 the player's read-only interface queries, and its second step (§10-§11) turns two known limits into rules: in D5 no thread allocates or frees while it holds the deck lock (player-1), in D3 a FAT the kernel set read-only is not written again and a replace not known to be on the stick is a failed try (stick-1, stick-2); Addendum 85, test player 6f (a development build, not in an image), adds to D4 the 4 s kept before the CUE point and each hot cue, the per-frame record, the two recorders never recording at once and neither above 48 kHz (DECISIONS Q211), and to D8 that no refresh set is judged after its 5 minutes; Addendum 86, test player 6f2 (a development build, not in an image), adds to D4 the 1 s kept from the CUE point and each hot cue (DECISIONS Q217, Q218) and no recording above 44.1 kHz (Q220), and to D5 the silent stop in the audio thread's render and the audio thread's and the 1 ms reader's own counts once a second, and since its check (its low L1, Addendum 86 §14) that the decoder frees a cue slot's buffer the audio thread reads without a lock, safe only with that thread SCHED_FIFO on the one core). Sources: FINDINGS Addenda 30, 38, 40–44, 48–55, 57, 58, and
BRINGUP §0.

This file is the contract that every image, script and binary in the project must meet. The rest of the project
changes; these rules change only when a new fact about the unit changes them, and FINDINGS records that fact. Every
rule names the check that enforces it. Unless a rule says a person checks it, that check runs in `verify.sh`. Before
any image is offered for flashing, a **release run** of `verify.sh` must end with 0 failures:
- every step runs, with no `MDJ_DEV=1`;
- a leg this file relies on can't be skipped there: a missing prerequisite is a failure;
- the only skips a release run allows are player legs (real tracks, artwork, fonts). An image that contains the player
  is cleared only by a release run with no skip at all, because D4 needs the real tracks (`MDJ_REAL`): run it with
  `MDJ_CLEAR=player`, which turns those skips into failures. The run's last line says for which images the gate
  holds.

## 1. What counts as a brick

**Hard brick.** The unit no longer reaches a working firmware, and the only way back needs a PC on the rear USB-B in
the boot ROM's recovery mode, or opening the case for the serial console. Typical causes:
- an SB stream the ROM refuses;
- an initramfs the kernel can't unpack;
- a damaged boot area;
- a ROM bit or fuse set by mistake.

**Soft brick.** The unit boots our image, but the stock app never starts, and the stock app is where the SHIFT+USB
updater lives. From the front panel the unit looks dead. A reboot loop counts as a soft brick too: `kernel.panic=1`
(set by `exportfs.sh`, which inittab runs once after rcS) reboots the box a second after a panic, so a panic at every
boot never stops on its own. A panic before `exportfs.sh` runs hangs the box instead (the kernel's default is 0).

**Both are forbidden.** So is any change to the chip that outlives a reflash (OTP fuses, the ROM's persistent bits).
The one exception would be a deliberate, documented step done by hand (§4 G, shelved).

## 2. The ways back

| # | way back | needs | status | how we'll know |
|---|---|---|---|---|
| 1 | the stock app's updater (SHIFT+USB) with the stock 6.10 file (sha256 `d0983e3f…ab630`) | the stock app to run | Gemini's own path. It checks the file before it writes (Addendum 43 §1) | every flash we do goes through it |
| 2 | our hatches: `MDJ_STOCK` on a stick; with the add-on image (H, Addendum 50), simply no `MDJ_PLAYER` stick — pull it and power-cycle | for `MDJ_STOCK`: our checker parses and runs on the box. For the add-on's pull-the-stick: nothing of ours — the stock keep-alive is baked unchanged (E3) | 97 checks under the box's BusyBox (91 before Sander's decisions of 2026-11-14, 83 before Addendum 58's seventh review, 79 before its sixth, 78 before its fourth, 76 before its second, 67 before its first, 64 before Addendum 58), a 240-boot soak once (240/240, Addendum 42) and 24 soak boots in every gate run, none of them in add-on mode (Addendum 58 review F31), `test_addon.sh`. On-unit dry run pending | v2 report: `checker_syntax.txt`, `checker_dryrun.txt` |
| 3 | firmware copy #1. The ROM turns to it after a read error in copy #0 (it then sets NAND_SECONDARY_BOOT and resets), through the second LDLB and DBBT | a stream in copy #1 that opens with the chip's key; the second LDLB and DBBT intact; and, to get back to copy #0, an updater in copy #1 that rewrites copy #0 and clears the bit, since nothing else in 6.10 clears it | **unknown**. Updates never write it | v2 report: gate item G1 (`tools/mdj_report_check.py`), which shows the stream valid and the structures consistent, not that the ROM's secondary boot loads it |
| 4 | i.MX23 USB recovery mode, PC on the rear USB-B | recovery not fused off; the USB switch (GPIO 27) on the rear socket at reset; a way in: nothing bootable, FORCE_RECOVERY (needs software: a shell or our code), or the recovery switch (PSWITCH held while USB is plugged in; whether the MDJ's power button can do that is unknown) | **unknown**. v2 reads the fuse words and `tools/mdj_report_check.py` decodes them (gate item G2, Addendum 48). The switch position at reset is unknown | `regs.txt` → G2 |
| 5 | serial console: AUART1 `ttySP1`, 115200 baud, a root shell from inittab | opening the case, a 3.3 V USB-serial adapter, and finding the pads | not done | step F |

Ways 1 and 2 depend on software working. Which way covers which brick (Addendum 49):
- **A failed flash** (copy #0 unreadable): the ROM falls back to copy #1 (way 3), or enters recovery when nothing is
  bootable (way 4). Both are unproven until the report, and this is a risk of every update, Gemini's own included.
- **A soft brick** (Linux boots, the stock app never starts): only our hatches (way 2) and the serial console (way 5).
  The ROM doesn't fall back to copy #1 while copy #0 reads cleanly, and getting into recovery then needs software or
  a recovery switch nobody has tried.

So **the serial console (F) must be in place before a boot-owning player image**: it is the only way back from its
soft brick that depends neither on our code nor on untried ROM behaviour.

**The add-on image (Addendum 50) is not a boot-owning image**, and its soft-brick class has an off-switch: the stock
boot path is baked unchanged, our code runs only as a backgrounded child of rc.local, and it takes the box over only
when a `MDJ_PLAYER` marker is on an inserted stick. Pull the stick and power-cycle, and the next boot is a stock unit —
no serial console, no ROM behaviour, no code of ours in the way (E3). F is therefore not a precondition for it.

## 3. The rules

### A. Images: what the boot ROM and the updater see
- **A1. Same as stock everywhere except the initramfs region.**
  - The image is exactly the stock size, and only the stock 6.10 file is ever built on (`initramfs_rebuild.open_stock`
    checks its sha256).
  - The header, section table, key dictionary, boot TAG, bootlets and every other boot command are byte-identical to
    stock.
  - The kernel LOAD differs only in its CRC and checksum; inside its payload, only the initramfs region changes.
  - **Checked by:** `initramfs_rebuild.verify` in both builders. It refuses a reference that isn't the stock file. It
    compares every file byte outside the encrypted section with stock, then the decrypted section byte by byte: only
    the initramfs region and that LOAD's checksum/CRC fields may differ. `firmware/imgverify` makes the same byte diff
    with independent code.
- **A2. The ROM's rules, checked by four independent implementations.**
  - The rules: header SHA-1; DEK unwrap with the zero KEK; every command checksum (`0x5a` + sum of bytes 1..15);
    every LOAD CRC (CRC-32/MPEG-2 over the data padded to 16); the trailer SHA-1.
  - The implementations:
    - ours: `firmware/sbv2_pack.py --check`. `pack()` refuses to return an image that fails;
    - Rockbox `sbtoelf`, two revisions, plus an independent tomcrypt decryptor (`firmware/imgverify`);
    - for the initramfs, the vendored Linux 2.6.31 unpacker (`firmware/imgverify`);
    - the unit's own updater: the stock `kobs-ng imgverify` under qemu (`firmware/kobs_imgverify.sh`). It checks
      every rule except the LOAD CRCs. It must also refuse a copy with a damaged trailer and one with a damaged
      header.
  - *Why:* Addendum 42's packer wrote plain-sum checksums. The updater would have refused that image, but only the ROM
    checks LOAD CRCs.
  - **Checked by:** `verify.sh` §3; `sbv2_pack.py --selftest` (negative tests included).
- **A3. An initramfs the 2.6.31 kernel unpacks to the intended tree.**
  - The gzip header flags are 0 (that gunzip skips only FNAME, and it doesn't check the CRC).
  - The gzip is at most 7,342,846 B and zero-padded to that cap. The padding is load-bearing: any nonzero byte after the
    gzip breaks the unpack, and one that starts no known format makes the stock kernel's unpack_to_rootfs step by a stale
    offset and run off the slot (Addendum 57, the kernel's compiled code emulated).
  - Our members are appended before the stock `TRAILER!!!`. The last writer of a path wins.
  - Only plain regular files are appended (no link, device, directory, setuid), under plain paths whose parents are
    directories in the stock rootfs, and a stock path only if it is a regular file there. So the last member of each
    path is exactly what the kernel leaves.
  - **Checked by:**
    - `initramfs_rebuild.append_and_pack`, the one build path, which fails closed: stock input only, the members as
      above, gzip flags, the cap and a round trip. `sbv2_pack.py` has no command that writes an image;
    - `initramfs_rebuild.verify` on the result: gzip flags 0, zeros after the gzip, and a cpio that is stock's
      records byte for byte, then exactly the expected members, then stock's `TRAILER!!!`;
    - `firmware/imgverify` L1: the kernel's own `unpack_to_rootfs`, with the tree compared against an independent
      cpio read;
    - `firmware/test_firmware.py`, which feeds each of these a case it must refuse.
- **A4. The shipped image is the reviewed code.**
  - The members the kernel will leave (the last of each path) equal this tree's sources and fresh builds.
  - The ARM cross-build is deterministic (zig 0.17.0), so an image's hash identifies its sources.
  - *Why:* Addendum 42, finding A1, where three of the four ways back were missing from a shipped image.
  - **Checked by:** `firmware/gci_members.py --expect`; a second build compared byte for byte (`verify.sh` §2).
- **A5. The boot path is changed in one member only.**
  - Instrument images and the add-on image change only `/etc/rc.d/rc.local` (everything else they carry is under
    new, non-boot names). Player images change only `/usr/bin/cdmp_next_checker.sh`, which becomes the wrapper.
  - These stay byte-identical: the kernel, `inittab`, `rcS`, `cdmp_next`, BusyBox, `kobs-ng`, `modexample.ko` — and
    for the add-on, the stock `cdmp_next_checker.sh` too.
  - Compared with stock, exactly the image's own members are added or changed, and nothing is removed.
  - **Checked by:** `firmware/gci_members.py --changed-vs STOCK` in `verify.sh` §3 (the enforcement point: the
    builders' member lists are hard-coded, and `build_addon_fw.py` additionally refuses any member that would replace
    a stock file other than rc.local).
- **A6. Only recorded images get flashed.**
  - Every image offered for flashing has its full sha256 in `docs/RELEASES.md` as CLEARED. `verify.sh` rebuilds the
    cleared instrumentation image and requires that exact hash.
  - The player builder runs only with `--test-only` until a player image is cleared.
  - Both builders refuse to write over the stock file and refuse output names the unit's updater lists. Rename the
    copy on the stick, never on the PC.
  - They write the output only after every check has passed: `OUT.partial` is created new (never over an existing
    file), verified, then renamed. A failed build leaves nothing behind.
  - **Checked by:** `verify.sh` §3; a person, against `docs/RELEASES.md`, before every flash (BRINGUP §0).

### B. Boot scripts: the rc.local block, the checker, the wrapper
- **B1. Written for the box's shell, BusyBox 1.15 ash with 63 applets.**
  - No `$(( ))`.
  - No redirection on a special built-in. `: > file` exits the shell when the open fails.
  - x-prefixed `test` comparisons.
  - Only stock applets: there is no `cut`, `chmod`, `head`, `tail`, `wc`, `uname` or `usleep`.
  - Whole-second `sleep`s only.
  - *Why:* Addendum 41's checker passed dash and died at parse time on the box.
  - **Checked by:**
    - `sh -n` under the real ash;
    - `firmware/instrument/static_rules.py` for the logger. The builder refuses to build without it. Nothing runs
      from inside quoted text (no `$( )`; a backtick runs only `up`, `memfree`, `avail`, `cat` or `pidof`), and no
      command runs another one (no `eval`, `exec`, `.`, `env` or `time`; `nice` and `sh` only in their exact forms).
      `--selftest` plants 37 mutations, each of which must be caught by the rule it breaks;
    - the static audit in `player/tests/checker_test.sh` for the checker and the wrapper;
    - behaviour tests on the box's own BusyBox: `player/tests/checker_test.sh`, `player/tests/boot_soak.py`, and
      `firmware/instrument/test_logger.sh`, the last in a chroot of the stock rootfs.
- **B2. Nothing we add can hold up init.**
  - rc.local additions run in the background with stdin, stdout and stderr on `/dev/null`.
  - The checker is reached only through the wrapper. If the checker returns, dies, is missing or fails to parse, the
    wrapper runs the stock keep-alive loop.
  - **Checked by:** the wrapper scenarios in `checker_test.sh`; `test_logger.sh` (`rc.local start` returns at once).
- **B3. The stock app is always reachable.**
  - `MDJ_STOCK` (any case, extension, file or folder) means stock.
  - Exit 42 or a hand-over note means stock.
  - These move to the next candidate, ending with stock: exit 43, 3 exits within 30 s, 5 abnormal exits in 10 min,
    a stopped heartbeat.
  - The player runs only **opt-in**: with no `MDJ_PLAYER` stick at power-on, the unit is a stock unit (Addendum 43
    H, realized by the add-on image of Addendum 50, where the checker runs in add-on mode from rc.local).
  - **Checked by:** `checker_test.sh` (97 checks: 68 of the player image, 27 add-on ones and 2 of the emulator itself:
    [0] no symbolic link or folder in its command set (wrappers, or in dash mode copies of the host's applets; a hard
    link is not seen: B-c2), and [38s] its mount stub's EBUSY model. They cover no marker, `MDJ_NET` without and with a
    token, `MDJ_PLAYER` with `MDJ_STOCK`, and the `MDJ_PLAYER` takeover of a running stock keep-alive, started before
    and 4 s after the checker, init's child or, 4 s late, a live subshell's (the fallback for no match of init's:
    Addendum 58's fourth review). Since Addendum 58 they also cover a `cdmp_next` deaf to SIGTERM killed after
    `MDJ_TERM_GRACE`, and the update guard before every kill, the SIGKILL included. No kill happens while `kobs-ng`
    runs, or while the kernel log's last FB00 line is FB00(1): at the takeover's start, once the keep-alive is stopped,
    with kobs-ng never started or already ended, and after an earlier update whose FB00(1) line has left the ring. A
    completed update does not block the takeover. The update path leaves `/tmp/0` mounted and drops the RAM player. A
    real fork of a stock-shaped keep-alive listed before it, with an update starting at the guard's first read, ends
    with one cdmp_next and one keep-alive loop, and the guard's `dmesg` must be plain (Addendum 58's second and third
    reviews). Since its sixth review: the fallback log written after a crash loop whose player left the stick mounted
    read-only (boot-1), the takeover at the shipped `MDJ_TERM_GRACE` (8 s) inside the 20 s deadline (boot-3), and the
    keep-alive told from its fork when their names have blanks (critic-2). Since its seventh: the fallback log appended,
    never rewritten, nothing at its 1 MiB cap, and nothing written (no read-write mount at all) to a stick with
    `MDJ_READONLY*` seen at the boot's peek, swapped in later or on another stick examined ([38]–[38f], boot-1; two swap
    cases are known limits Sander accepted, one on 2026-11-13 and the second, unreachable by its verifier's measure, on
    2026-11-14: B5); [38]'s precondition read from the trace (boot-2); a fork whose name holds `) ` ([40c], boot-3).
    Since Sander's decisions of 2026-11-14: pid 1, a stand-in init with the keep-alive's string in its argv, listed by
    the fallback alone before a late keep-alive and beside a decoy after it, never signalled, while the keep-alive,
    cdmp_next and the decoy each get the takeover's TERM ([37m], the eighth review's boot-6, the TERM lines since the
    narrow review's boot-1: E3); a failed append silent on the console and logged as "could not append", the `MDJ`
    folder gone at the read-write mount ([38g]) or every write failing on a full stick ([38h]), and an append made
    before any player log exists logged as appended ([38d]; its boot-1). The whole test runs in a PID namespace of its
    own) and `boot_soak.py`. How the opt-in path meets the review of Addendum 49:
    - the decision follows one read-only peek; `MDJ_STOCK` anywhere wins over `MDJ_PLAYER`; without the marker no
      stick binary runs and nothing is taken over (before the decision the checker also loads the driver, makes its
      nodes and copies `MDJ/mdj_player` (≤ 4 MiB) into RAM; in observe mode and after a hand-back that copy stays in RAM —
      Addendum 57; a takeover stopped by a stock update removes it — review of Addendum 58);
    - the marker is matched exactly (`MDJ_PLAYER` in any case, file or folder; not `mdj_player.armv5`,
      `MDJ_PLAYER_OLD` or `MDJ_PLAYER.txt`), and the player-path variable is `MDJ_PLAYER_BIN`;
    - every scenario runs under the box's own ash with the stock applet set, through the real stock loop;
    - the add-on has no wrapper (the checker is backgrounded from rc.local, and a parse error there leaves a stock
      unit); v2 bakes the current checker and wrapper, so its on-box dry run validates what ships;
    - RAM: the add-on's baked files add ~0.5 MiB to the RAM-resident rootfs; G4's measurement says what the stock app
      can spare.
    - What the opt-in path does **not** protect against: a player that hangs before its first heartbeat holds the
      control devices (the watchdog is armed only by a first heartbeat, so an old build without one is never killed).
      That is a dead panel until the stick is pulled and the unit power-cycled — the documented recovery, never a brick.
- **B4. Bounded RAM.**
  - `/tmp` is ramfs, which has no size limit: whatever is written there is RAM taken from the stock app and the
    kernel.
  - A player from the stick is copied to RAM only if it is at most 4 MiB.
  - The logger's extracts need MemFree ≥ 20 MiB, measured after `drop_caches`.
  - Logs are capped (the player's at 1 MiB per run, rotated).
  - **Checked by:** `checker_test.sh`; `test_logger.sh` (the low-RAM scenario).
- **B5. Once per boot, quiet on NAND.**
  - No periodic write loops.
  - At most a handful of `sync` calls, because each one commits the mounted settings UBIFS (Addendum 44): six per
    report.
  - **Checked by:** `static_rules.py` (at most five `sync` in the text); `test_logger.sh`, which counts the calls of
    a whole report (at most six).
  - The checker, the wrapper and the add-on block run no `sync` at all. The checker's one, after
    `MDJ/last_fallback.log`, went in the review of Addendum 58: the peek's unmount writes the log. A read-only mount of
    the stick that a crashed player left on `/tmp/0` is detached first (`umount -l`): the kernel keeps one superblock
    per device and refuses the peek's read-write mount beside it (EBUSY), so until Addendum 58's sixth review (boot-1)
    the log was lost after a crash loop or a watchdog give-up, not delayed as this rule said (`checker_test.sh` [38],
    whose mount stub refuses the same way). The detach does not help while another process still holds that mount (a
    shell's cwd on `/tmp/0`); the log is then lost as before (boot-2). Since the seventh review the log is only ever
    appended to: a rewrite frees the old chain first, and a pull before the unmount has written everything can leave the
    entry on clusters the FAT marks free (S1's damage); an append frees none. Nothing is added once the file holds
    1 MiB, nothing is written to a stick with `MDJ_READONLY*`, and the stick is mounted read-write only for an append,
    after one read-only look ([38]–[38f]). One case is a known limit, which Sander accepted on 2026-11-13 as an
    exception to his rule of 2026-10-31, as the question put it to him: a multi-volume stick swapped in "at a precise
    moment, after the checker's first look" (FINDINGS Addendum 58 §1.6, the eighth review's boot-2). The look re-reads
    only the last volume the boot examined, so a multi-volume stick swapped in at any time since the boot's peek whose
    `MDJ_READONLY*` sits on another volume can get one record appended at a give-up: a wider reach than the question
    gave, and a fix, a read-only look at every volume, cheaper than its second scan of the stick (on a stick that
    stopped answering, a mount's wait per volume; the narrow review's record-1; FINDINGS Addendum 58 §17 asks him
    whether his acceptance stands). A second is a known limit too, which he accepted on 2026-11-14 (FINDINGS Addendum 58
    §19): the look's verdict is not checked again before the read-write mount, so a stick swapped in between would be
    written; its verifier found it unreachable: the window is 7–35 ms, usb-storage waits 1 s before it scans a new
    stick, and a stick only pulled then fails the mount. The marker check reads the root with a shell glob, so a root
    that lists only in part counts as writable, where the player fails closed (B-c3; FINDINGS Addendum 58 §1.6).
    **Checked by:** `brick_audit.py` R8: the word `sync` anywhere in their code is a violation, with plants in all
    three. A word broken up by quotes, or made by a glob or an expansion, is not seen (FINDINGS Addendum 58 §7); a
    backslash outside quotes is refused there (R3).

### C. Persistent state: NAND, ROM bits, fuses
- **C1. No NAND writes, ever.**
  - Nothing we ship opens `/dev/mtd*`, `/dev/mtdblock*` or `/dev/ubi*` for writing from its default paths. `mdj_netd`'s
    options are not judged by a device guard: it appends its log to whatever `--log` names, and `--udhcpc`, `--zcip` and
    `--shell` name commands it runs as root, so an option can make it do what a typed command can. The checker passes it
    fixed `/tmp` paths; any other value takes a command typed in a root shell, E2's class (Addendum 58's sixth review,
    input-1).
  - Nor can an option make the player open such a device (review of Addendum 58, G4). Every device it opens for writing from a path an
    option can name (`--keyb`, `--vfd`, `--fb`, `--tty0`, `--pcm`, `--pcm2`, `--jog FILE`), and the write-back's temp
    files, whose names follow `--settings` and `--stick` (`mdj_tmp_open`; Addendum 58's second review, S17), is judged
    on the open descriptor by its number, before any ioctl, mmap or write: char 90 (MTD), block 31 (mtdblock) and char 1
    (the memory devices) are refused with EACCES and a log line (`mdj_devguard.h`); since Addendum 74 also char 10:63, the
    stock kernel's mxs_viim (alias `/dev/mxc_mem`), whose mmap maps its register pages (DIGCTL and OCOTP: C4), and `--fb`
    may not be the panel driver's node (char 252: its mmap length is unchecked, D8); tty0 must also be a terminal (`isatty`).
    `MDJ_HANDOVER` and the sim's `--sim OUT` are judged with `stat` at start; `--sim OUT` accepts the null device (char
    1:3) and refuses every other MTD or memory device (exit 2); the sim's screenshots under `--shots` and the diagnostics'
    `diag_screen.ppm` are judged the same way before their open. `mdj_output_test` takes no device paths: it always opens
    `/dev/keyb` and `/dev/vfd`. Not judged: UBI nodes (dynamic majors: the shim and the syscall audit below refuse them by
    name), and the hand-over note's open at shutdown (judged at start only).
  - Nothing we ship runs `flash_erase(all)`, `nandwrite`, `ubiformat`, `ubiattach`/`ubidetach`/`ubimkvol`/`ubirmvol`
    or `mtd_debug`.
  - `kobs-ng` is called only by the logger, and only as `dump`, `extract -1` or `extract -0`, spelled exactly. Any
    other first argument reaches `init_main`, which rewrites every boot structure and both copies. (It opens
    `/dev/mtd0` read-write even for these, but neither path reaches a write, erase or bad-block call: Addendum 49.)
  - Nothing else names `kobs-ng`, except the checker's one line `updating()` (Addendum 58): it asks `pidof` whether a
    stock update runs, before every kill of the takeover. R3 pins that line whole. No shell script here may define a
    function or alias named after a stock applet, an ash builtin or a stock binary. Nor may one run text the audit sees
    only as data (`eval`, `trap`, `source`, `.`), or set PATH; only the add-on block and the logger set it, to exactly
    `/bin:/sbin:/usr/bin:/usr/sbin`. Nor may one use the word `command` or a backslash outside quotes, run `dmesg` with an
    option, or write into `/bin`, `/sbin`, `/usr/bin` or `/usr/sbin`: `cp`, `mv`, `ln`, `install` or `tee` with a bin
    directory or a file in one as its target (`cp -t` too), a redirection into one, a `cd` into one, and `rm`, `rmdir`,
    `mkdir`, `mkfifo`, `mknod` or `mv` there (Addendum 58's second, third and fourth reviews, S3, S19, boot-2, boot4-1: a
    file put there, or one moved away, would replace an applet the pinned line runs). Its plants show what it refuses; other
    spellings are not guaranteed to be caught (FINDINGS Addendum 58 §1.6). Both rules read the line with its
    quote characters taken out and take a command word with its path (`/bin/dmesg -c`, `"/sbin/pidof"`); they resolve a
    mid-path `/./` and `/SEG/../` and a leading `./`/`../` (so `/usr/./bin` and `/tmp/../sbin` and `./sbin` reach a bin
    dir), take a relative `bin`, `sbin`, `usr/bin` or `usr/sbin` as one (the scripts run in `/`), and leave a trailing
    `/sbin/..` as an argument in `/sbin` (reducing it to `/` hid a write to root from the `rm`/`mkdir` rule: the fifth
    review). The content of a quoted string stays visible, so a bin-write built in a string and then run — piped to a
    shell, written to a file and sourced, a `say() { sh -c "$*"; }` — is seen as the command it is (the fourth round blanked
    a message's text "where it cannot run", which the fifth review showed could not be judged soundly line by line and
    loosened the gate; the blanking is gone). The cost is a false positive on a harmless message that NAMES a bin-write (a
    verb plus a bin path, or an unquoted-looking redirect `-> /usr/bin/x`): none is in the four scripts, and a reword is the
    safe direction. They cover the logger too. So the `pidof` and `[` that line runs are the box's own (R3, reviews of
    Addendum 58), as far as a text rule can tell: a word split by quotes, a word made by a glob or an expansion, a write
    into a bin directory by a means the rule does not name, and the pre-existing gaps the fifth review listed (a relative
    path with no leading slash/dot, a `dmesg` with an fd redirect before its option, a clobber redirect) are not seen
    (FINDINGS Addendum 58 §7); the four scripts have none of them.
  - The logger may read `/dev/mtd0` (`cat`), never write it.
  - Otherwise the logger only reads, but for its report folder on the stick, a `drop_caches` write before each firmware
    copy's extract (one line, up to two writes a report), `kobs-ng extract`'s temporary copy in `/tmp` (B4), and its six
    syncs a report, each of which makes the stock settings UBIFS commit (B5). Of the `/proc` and `/sys` files and
    registers Addendum 58 §18 added, two did more than read on the stock kernel, though nothing persistent, and Sander
    dropped both on 2026-11-13: `cpuinfo_cur_freq` (a read can send frequency-change notices) and
    `/proc/sys/vm/dirty_writeback_centisecs` (each read re-arms the kernel's periodic write-back timer: the ninth
    review's boot-1). The ones left were found pure in the stock kernel image: the six clock registers, which the kernel
    reads with the same 32-bit loads; the three cpufreq files, whose show functions only read; the other `/proc/sys`
    settings, whose handlers act only on a write; and `/proc/timer_list`, by the ninth review's boot reviewer's reading
    only. That is reverse engineering, not a gate check (FINDINGS Addendum 58 §18, §19). **Checked by** (that nothing
    else is written): `static_rules.py`'s write rule and its plants (a scheduler setting, a cpufreq file,
    `kparams.txt`'s loop variable), `brick_audit.py` R7, and `test_logger.sh`'s whole-root snapshot of the fake `/proc`
    and `/sys`.
  - NAND reads wait for a running stock updater to finish.
  - The settings volume (mtd1) belongs to the stock app, and so does its `flash_eraseall /dev/mtd1` recovery path.
  - The Addendum 55 build breaks this in a takeover (Addendum 57): the stock app's settings UBIFS is often still
    mounted, and every player `sync()` then makes UBIFS commit on mtd1 — the stock filesystem's own data, never the boot
    area, but unbounded (phantom key presses mark the settings dirty again and again), unlike the logger's syncs, which B5
    bounds (the boot scripts have none since the review of Addendum 58). That is one reason stage 3 was on hold (Addendum
    57). Since Addendum 58 the player has no `sync()`. A file it writes to the stick replaces the old one in an order a
    pull cannot break (`mdj_replace`, `mdj_fsync.h`): the temp file written and fsync'd, the old file held open across
    the rename, the temp's folder fsync'd, the renamed file opened and fsync'd, the old file closed and its folder
    fsync'd. Every fsync reaches only the stick. On 2.6.31 vfat the read-only remount after the write is the commit
    point: it syncs the stick and, while a replaced file is still held open (after a failed fsync), is refused with
    EBUSY; the player then lets the file go and remounts (D3).
  - **Checked by:**
    - `firmware/brick_audit.py` R1–R3 and R7, over everything that runs on the unit. That covers a device named by path,
      by name in a string or as a shell word, as a filesystem type or by device number, a path under the stock app's
      settings UBIFS (`/mnt/settings`: mtd1), every flash, NAND and UBI tool of the stock rootfs (the list is checked
      against the rootfs: `--stockroot`), and Gemini's `u` and `/create_ubi.sh`; R8 (Addendum 58 and its review): no
      global sync. In C that means sync called, used as a function pointer or in a macro; the syscall by name, or by
      number 36 in any spelling, whatever follows the number and across a line break; or a string that is a sync
      command: `system("sync")`, `/bin/sync` to exec, `"sync"` as argv[0], or a constant such as `"busybox sync"` or
      `"sh -c 'sync'"`, or one with a redirection, an option or a shell keyword (`"sync >/dev/null 2>&1"`,
      `"if sync; then :; fi"`), and `*sync` as a pointer. The boot scripts may name no sync at all. What R8 does not see
      (a line splice or an escape inside the name such as `"\x73ync"`, an `svc` with r7=36) is listed in FINDINGS
      Addendum 58 §7; the syscall audit below fails on any sync a traced run makes, the stick-writing sessions included
      since the second review (T1). `--selftest` plants 209 violations (145 before Addendum 74, which added 27 for D8 and
      three for mxs_viim, C4; 175 before test player 5, whose 19 are D8's refresh wait; 194 before Fable's second opinion on
      A59, whose 11 are the device numbers of C1, C4 and D8 read as the code reads them, FINDINGS Addendum 82 §26; 205 before
      test player 6e, whose 4 are D8's retry pass, FINDINGS Addendum 84) and
      requires 6 harmless lines unflagged: the independent reviews' sets, the add-on block, and the checker's pinned
      `updating()` line with anything changed. The
      review of Addendum 58 and its check added these: a `pidof` function and alias; a `[` function in the wrapper; a
      `pidof` function in the logger; an `eval`, a `trap`, a `.` and a `source` in the boot scripts; a PATH of the
      checker's own; a sync in each boot script; `system("sync")`; an `execl` of `/bin/sync`; `"busybox sync"` and
      `"sh -c 'sync'"` as constants; sync through a function pointer (also after a `'"'` char literal) and through a
      macro; `syscall(0x24)`; `syscall(36+0)`; and a syscall split over two lines. The second check of the fixes added
      the sync strings with a redirection and a shell keyword, `*sync`, an escaped `\pidof()`, `command .` and a
      `P\ATH=`; the second review a `dmesg -c`, an `ln` onto `/sbin/pidof`, a `cp` onto `/usr/bin/kill` and an
      `echo … > /bin/pidof` in the add-on block; the third review `cp … /sbin`, a quoted `"/sbin/pidof"`, `/bin/cp`,
      `cp -t /sbin`, `rm -f /sbin/pidof`, `mkfifo /usr/bin/pidof`, `dmesg 2>/dev/null -c`, `/bin/dmesg -c` and a
      `dmesg -c` in the logger; the fourth review an `mv` out of `/sbin`, a relative `sbin/pidof`, `/usr/./bin/kill`,
      `cp -a DIR/. /`, and a bin-write built in a string and run (a `$(…)` and a backquote in it, piped to `sh`, written
      to a script by a redirection or through `>&3`); the fifth a group piped to a shell, and `cp … /sbin/..` and
      `rm -rf /sbin/..` (a trailing `/..`, caught as an argument in `/sbin`); Addendum 58 §18's fourth round, in the
      logger, a cpufreq write, a write through `kparams.txt`'s loop variable and a clock register's `rr` call in
      regutil's two-argument write form (refused as a form: `rr()` passes only the address, so that line reads; "a clock
      register written" until the ninth review's gate-3). Each must be caught by its rule;
    - `static_rules.py`, which pins the logger's lines;
    - `test_logger.sh`, which runs the logger with every forbidden tool replaced by a stub that records the call, in
      its own PID and mount namespace, and requires that no forbidden tool ran in any scenario;
    - `single_open_shim.c`, which refuses and logs any `open`/`fopen`/`creat` of a NAND or memory device, and any
      open for writing under `/proc` or `/sys`, while the player's device path runs. It judges the normalised path,
      follows symlinks, and checks the device number of whatever does open; its test proves 14 ways in are
      refused, two of them the kernel's fuse interface (C4). It wraps the host build only;
    - `syscall_audit.py`, which reads every call the shipped ARM binaries make under qemu, with its arguments, and fails
      on an open of an MTD, UBI or memory device, a write under `/proc` or `/sys`, an MTD device node, a NAND mount, a
      reboot, module or swap call (Addendum 49), or a `sync` or `syncfs` (review of Addendum 58). It sees the paths the
      simulations run, not all code (since Addendum 58's seventh review the three diagnostics sessions too; a trace
      given to it that is missing, empty or holds no traced call fails it, gate-9; its `--selftest` runs in verify.sh
      §5);
    - for the device guard: `display_safety_test.c` [2] [3] (crafted numbers, mxs_viim's 10:63 among them, model nodes and
      the real `/dev/null`, `/dev/zero` and `/dev/full` as `--fb`, `--tty0`, `--keyb`, `--vfd` and the jog display) and [8]
      (the panel driver's node and mxs_viim as `--fb`; a memory, MTD or mxs_viim device behind `/dev/fbuf`), `audio_safety_test.c` [4]
      (`--pcm`, `--pcm2`), `tests/devstart_test.py` [3] [5] (the player's real start with memory devices as its options,
      `MDJ_HANDOVER` and `--sim OUT`).
- **C2. Our code never asks for a write of the ROM's persistent bits (HW_RTC_PERSISTENT0–5), with one exception: the
  allowed `0x4004FE00` (headphone power-up) sets PERSISTENT0 bit 19, as the stock kernel and the stock app do on every
  boot.**
  - That includes the driver ioctls that write them: `0x4004FB00` (PERSISTENT1 bit 1, NAND_SECONDARY_BOOT) and
    `0x4004DC00` (PERSISTENT4).
  - The exception in detail: `0x4004FE00` with 1 sets PERSISTENT0 bit 19 through its SET register. The stock kernel's
    own `mxs_codec_dac_enable` writes the same bit on every boot, and the stock app sends the same ioctl, so the
    persistent state after our player is a stock boot's (Addendum 57; the text before said PERSISTENT0–5 were never
    written, which was not true of this ioctl).
  - FORCE_RECOVERY (PERSISTENT1 bit 0) is never written either.
  - The stock updater sets and clears bit 1 itself around its write. That is Gemini's code, not ours.
  - Only step G would write one of these bits, by hand, and G is shelved (§4).
  - **Checked by:** `brick_audit.py` R5 (the never-send ioctls) and R6 (no RTC/OCOTP/POWER register address in our
    code, in any case); C3.
- **C3. `/dev/mem` is read-only.**
  - `regutil` is called only by the logger, with exactly one argument (argc 2 = read; argc 3 = write), and only for
    the 19 allowlisted addresses: Addendum 44 §2's 13, and since Addendum 58 §18 (the fourth round, on Sander's
    decision of 2026-11-12 that the report reads the CPU clock) the six clock registers of CLKCTRL (PLLCTRL0, CPU, HBUS,
    EMI, FRAC and CLKSEQ, each read at its own address, never at its SET, CLR or TOG alias).
  - Nothing else touches `/dev/mem` or `/dev/kmem`.
  - **Checked by:** `brick_audit.py` R1 and R3; `static_rules.py` (since Addendum 58's ninth review three rules with
    plants of their own: regutil only inside `rr()`, exactly that line; every `rr` call a name and one literal 8-hex
    address; the addresses read exactly the allowlist, each once; not pinned, measured by the narrow review's boot-2:
    the literal-address clause, which no plant tests alone (a looser form rule leaves such an address to the allowlist
    compare), the name's form, a label only, and an allowlist compare cut to a count, which would let one register be
    swapped for another unseen there); `test_logger.sh` (the 19 one-argument calls, which catch such a swap when the
    logger runs).
- **C4. OTP fuses are never written.** A fuse can't be un-blown. The crypto key, the boot-mode fuses or
  DISABLE_RECOVERY_MODE (ROM0 bit 2) are a hard brick no update fixes. Only reads of OCOTP ROM0–2 and VERSION are
  allowed, through C3. We found two software routes to a fuse write on this unit, and we use neither (Addendum 48 §5):
  - `/dev/mem` writes to the OCOTP controller, which C3 forbids;
  - the stock kernel's own OTP interface, `/sys/uid/otp/id`: once the `unlock` parameter of `unique_id` is set, a
    write there blows fuses. By default it reaches words 0–4 (the customer words and the first crypto-key word);
    the `otp_full` parameter opens every word, ROM0 included. We write nothing under `/sys` and never name this
    interface.
  - a third, found with Addendum 74: the stock kernel's mxs_viim (`/dev/mxs_viim`, alias `/dev/mxc_mem`, char 10:63),
    whose mmap maps the DIGCTL and OCOTP register pages, uncached, for the length asked. We never name it, and the device
    guard refuses it whatever path an option gives (C1).
  - **Checked by:** `brick_audit.py` R1 (mxs_viim and mxc_mem by path or name, and its number: makedev(10, 63) in any C
    spelling, or a mknod of char 10:63 as the box's BusyBox reads it, since Fable's second opinion on A59), R3, R6 (register
    addresses, and any mention of `/sys/uid`, `unique_id` or `otp_full`, however the path is spelt) and R7 (no writes
    under `/sys`); at run time the shim refuses writes under `/sys` (`single_open_test.sh` tries this interface twice);
    the device guard: `display_safety_test.c` [3] [8].
- **C5. Never-send ioctls on `/dev/keyb`** (the driver's code, Addenda 38, 43 and 49). The driver dispatches 21
  commands; everything but the five allowed below is never-send. Named because they are dangerous:
  - `FB00` NAND_SECONDARY_BOOT;
  - `EC00` reset the SATA/USB bridge;
  - `E700` reset Ethernet;
  - `E900`/`EA00` the long-eject flag;
  - `DC00`/`DD00` PERSISTENT4;
  - `DE00` the DAC's sample-rate register (DACSRR, not its volume: Addendum 57);
  - `F500`/`F600`/`F700` slip blink. `F500` reads a 13-byte struct through a raw user pointer, so an integer there
    oopses the kernel;
  - `F400` the USB switch: 0 takes the front stick off the bus, and the `MDJ_STOCK` hatch with it.

  The code may use only the five allowed ioctls: DAC fix, HP power, HP hold-to-ground, ext-mute and unit type. The panel
  driver's flip (0x4004E800, Addendum 74) is not one of them and never goes to `/dev/keyb`: D8 allows it on its own node
  only.
  **Checked by:**
  - `brick_audit.py` R5. It finds a number in the driver's range in hex or decimal, an `_IO*()` macro, a computed
    `MDJ_IOCTL_` number or an ioctl through `syscall()`, and it requires every `ioctl()` call outside the two
    wrappers to name its request as one of the known ALSA, framebuffer, tty and network constants (the panel driver's
    flip wrapper is R9's, D8; its number may stand only in its own `#define` in `mdj_fb.h`, so not in `mdj_output.h`'s
    keyb block nor in `mdj_out_ioctl`'s allowlist);
  - `mdj_out_ioctl()` at run time: anything but the four audio ioctls gets EPERM before the driver sees it, and the
    unit-type query is the one other path;
  - `player/tests/ledproto_test.c` (62 checks), which includes that refusal.
- **C6. Every 14-byte `/dev/keyb` record carries USB mux = 1 (the stick).** A 0 drops the stick off the bus, and with
  it the `MDJ_STOCK` hatch while the player runs. **Checked by:** `ledproto_test.c`.

### D. The player process
- **D1. A player bug may kill the player, never the kernel.**
  - Driver records exactly as the driver reads them (43 B reads, 14 B writes).
  - One `O_RDWR` open of `/dev/keyb`: every cdmp_drv device is single-open.
  - Only the five allowed ioctls (C5).
  - Never blank the display: no FBIOBLANK with a nonzero value on the framebuffer and no TIOCL_BLANKSCREEN on a console.
    On this kernel every blank runs the panel driver's `release_panel`, which oopses (`clk_put(NULL)`); the LCD then
    stays dark until a power-cycle, and the oops kills the kernel's shared workqueue thread (inferred). The console's own
    600 s blank timer goes the same way, so a boot where the stock app never ran its "init lcd" must disarm it as the
    stock app does (Addendum 57): since Addendum 58 the player writes the stock app's two escapes, ESC[?25l then ESC[9],
    to tty0 once fb0 opens, before it reads the stick (only to a terminal, never to an MTD or memory device, never
    created; review F29: the write takes the console semaphore, which a blank that had fired would hold, so it comes
    before the step that may crash or stall), and pans fb0 to page 0 once per run, after its start hand-over check
    (review G1) — since Addendum 74 only when the panel driver's two buffers are not used (D8): their start normalizes
    the panel and the driver's record instead, and no pan is made while they are mapped.
  - Two cosmetic leftovers, documented, not fixed (Sander, review of Addendum 58):
    - The pan to fb0 that fixes INIT-5 leaves the driver's own record of the buffer on show (modexample's `cur_fb_addr`)
      stale. The player pans once per run, right after its start hand-over check. A run that hands the unit back at its
      start (`MDJ_STOCK` on the stick), or crashes while it reads the stick, has not panned. Suppose the unit goes back
      to the stock app later in a boot in which a run has panned, without a power cycle: SHIFT+EJECT, `MDJ_STOCK` on a
      stick inserted later or found at a later start, exit 43, or the checker giving up after a crash loop. If the killed
      stock app's last flip had gone to its own buffer (about half the takeovers), the new stock app draws one flip out
      of phase, and its display can tear until power-off. Nothing persistent is written. A power cycle clears it (G1).
      With the two buffers (D8, Addendum 74) there is no pan: the start leaves the record agreeing with the panel, every
      exit leaves both on fb0, and a crash leaves a state the stock app's own mmap repairs. The leftover remains only on
      the copy, the fallback.
    - The driver's slip blink (`slip_blink_handler` toggling `activeLeds` bit 21) is stopped only by its ioctl (F600) or
      by the handler itself, not when `/dev/keyb` is closed. If the stock app had a slip blink running when the takeover
      killed it, the SLIP LED (bit 21 since Addendum 58) can keep blinking under our player, outside its control, and the
      player's record of bit 21 is then wrong. A power cycle clears it (F37).
  - *Why:* an oops in the driver leaves the box in an unknown state, a panic reboots it, and a player that panics at
    every start is a reboot loop the checker can't count.
  - **Checked by:** `ledproto_test.c`, `single_open_test.sh`, `brick_audit.py` R5 (FBIOBLANK and TIOCLINUX are not in
    its ioctl allowlist) and R7 (no write to `/sys/class/graphics/fb0/blank`); the disarm and the pan:
    `display_safety_test.c` (Addendum 58; [1] the open pans nothing and `mdj_fb_pan0` pans once, [2] only a terminal
    gets the escapes) and `tests/devstart_test.py` [1]–[4] (the escapes before the stick, the pan only after the start
    hand-over check: neither a crash in the stick's parse nor an `MDJ_STOCK` start pans; [8]: in the two buffers no pan at
    all); no escape when fb0 does not
    open: the fail-fast leg and `single_open_test.sh` give `--tty0` a file and a pty they own and require them untouched
    (Addendum 58's sixth review, input-2: they ran with the host's own `/dev/tty0`, where a build without the fb0
    condition would have written the escapes unseen).
- **D2. Fail fast.** If the framebuffer, `/dev/keyb` or the audio device is missing, exit 43 so the checker moves on.
  **Checked by:** the device-path leg in `verify.sh` §5.
- **D3. Persistent writes go to the stick only.**
  - Settings and cue write-back replace a file in an order a pull cannot break (`mdj_replace`, Addendum 58 review F2):
    the temp file written and fsync'd, the old file held open across the rename, the temp's folder and then the renamed
    file fsync'd, the old file closed and its folder fsync'd. A folder the player makes on the stick is made durable,
    one level at a time, before anything is made in it: after its `mkdir` `PIONEER/` fsync'd for the FAT, then the
    parent of each level up to the stick root (the seventh review's stick-1: with the levels made first and one chain
    after them, a new folder's entry reached the stick before its parent's own cluster). That is `MDJ/` for a write on a
    fresh stick (`app_mdj_dir`, Addendum 58's second review S1: a folder made in the mount has its blocks on its
    parent's list, which its own fsync does not write), and the diagnostics' `MDJ/`, `MDJ/diag/` and `MDJ/diag/<n>`,
    each in turn (`app_diag`, through the same `app_fsync_chain`: its sixth review, stick-1, the diag having named its
    folder on the stick over a cluster that still held old bytes); the diag needs `PIONEER/` and makes nothing without
    it (stick-4). If a `mkdir` or one of those fsyncs fails, nothing is written in the folder: the cue save is a failed
    try with nothing staged, the settings stay pending (stick-6: both results were ignored), tried at most three times a
    mount, 10 s apart (the seventh review's stick-2: every main-loop pass before), and the diag stops, the stick
    remounted read-only. Since the eighth review's stick-1, stick-2 and stick-3 the owner is told: **any** failed
    settings write counts towards those same three tries — the read-write remount failing (on the unit's kernel a
    write-protected stick's fails EACCES: the ninth review's stick-3; this said the write itself was the only way such a
    stick that already holds `MDJ/` shows itself, which was so before the eighth round's fix), `MDJ/` not durable, or
    the write itself failing once `MDJ/` is durable — each try logged and the third toasted ("USB READ-ONLY: SETTINGS
    NOT SAVED" when the remount failed or the errno is EROFS, "USB WRITE ERROR: SETTINGS NOT SAVED" otherwise), once a
    mount, with the change left pending instead of dropped; any mount or remount re-arms the three — not a re-insert
    whose library does not load, where nothing is tried again until it loads (inert: `app_settings_flush` returns at its
    guard, so nothing is written, tried or logged; FINDINGS Addendum 58 §1.2's "Left"); and the diagnostics' failed
    `mkdir` and failed durability are drawn on the screen for 5 s, as the no-`PIONEER/` refusal is. This is no new write
    path, nothing is written outside the stick, and a settings file that is not the player's own is still never
    overwritten (FINDINGS Addendum 58 §1.2, §1.5). After a failed fsync the old file stays held until the read-only
    remount has synced the stick (refused, EBUSY, while it is open), then it is let go and the stick remounted. The cue
    pair's two temp files are both written before either rename, and a removed temp's folder is fsync'd at once. The
    stick is remounted rw only for the write. The boot script's one stick write, `MDJ/last_fallback.log`, is an append
    (B5).
  - Since release A59 (Sander, 2026-11-13 and 2026-11-30, DECISIONS Q49, Q196; FINDINGS Addendum 82 §11; Addendum 58 §1.2's
    "Left" had them as known limits): a FAT the unit's kernel sets read-only during a write (`errors=remount-ro`, its default,
    on a FAT it finds inconsistent) is written no more until it is re-inserted — the read-only remount after each write first asks
    the kernel whether the stick's folder may be written (`access`, `W_OK`: EROFS from a read-only vfat mount), and the
    player's own read-write remount, which cleared that state, is not tried again on it (stick-1); and a settings replace not known to be on the stick (an
    fsync of `MDJ/` or of the renamed file failing with the stick still in) is a failed try, the change pending, as the cue
    path counts it (stick-2). Stage 3 started with `MDJ_READONLY` on the stick (BRINGUP §6a step 3a), so no settings or cues
    are written until it comes off. **Checked by:** `tests/stickmount_test.c` (`verify.sh`, after §9: the kernel's flag and a
    replace not known to be on the stick, through the player in its sim mode), `cues_test` [12].
  - Everything else goes to RAM, bounded.
  - Never `reboot` or `poweroff`.
  - The settings file has no path until a stick sets one, so nothing can be written before that (the default was
    `/mnt/settings/…`, the stock app's settings UBIFS, until the second review of Addendum 45).
  - **Checked by:** `cues_test.c` ([10]–[12]: the order, a pair that cannot be written whole, a replace not known to be
    on the stick); `verify.sh` §6's write-back legs on a stick copy (a failed read-only remount, an `MDJ/` whose folder
    fsyncs fail, an unload after a failed write, a nearly full stick; since the sixth review a `PIONEER/` fsync that
    fails, which stops the cue write, the settings save and the diag: `MDJ_SIM_FSYNC_FAIL`; since the eighth review also
    a read-write remount that fails, `MDJ_SIM_RWFAIL=errno`, which reaches the `ro` half of the settings path's
    read-only toast in the gate, and since the ninth review (stick-3) each half of that toast alone: EACCES, a
    write-protected stick, and an NTFS stick whose `mkdir` of `MDJ/` the test answers EROFS — no leg mounts a real
    read-only filesystem) and §8's order of each replace as compiled for the unit (`tests/replace_order.py` on the ARM
    player's `qemu-arm -strace`, also on a stick without `MDJ/` for the cue write and for the settings save:
    `--mdj-new`; and the diag's folders on a stick without `MDJ/`, one with `MDJ/` but no `MDJ/diag/`, and one with
    `MDJ/diag/0`: `--diag`, each new folder the stick's own `PIONEER/` and then its parent fsync'd after its `mkdir` and
    before anything is made in it); `tests/stickwrite_test.c` (§6 and §8: the settings' three tries a mount, any failed
    try counted and the third toasted, the three re-armed by a remount, the diag on a stick without `PIONEER/`, stopped
    at each level and refused on a stick holding a file named `MDJ`, each refusal drawn, and since the ninth review the
    READ-ONLY toast's two arms); `brick_audit.py` R1, R2 and R4; `stick_test.c` (only `sd*` devices, never
    mtd/loop/mmc).
- **D4. Memory.**
  - The device path locks every page it maps (`mlockall(MCL_CURRENT|MCL_FUTURE)`, Addendum 51), so what the player
    *allocates* is RAM, not just what it writes: nothing may be sized for a worst case it does not use (Addendum 54).
    With every page locked the player holds 13–14 MB playing from its own stick and peaks at ~15 MB in a LINK session
    (Addendum 55: the library's tables sized to the export, 2 MB less per library held: A54 measured 15.7 and 18.6 MB);
    the box has ~35 MiB for it after the kernel and the root filesystem (Addendum 34; `free` at bring-up confirms).
  - Only what a track really needs grows with its length: its waveform (~3 MB per hour) and an MP3's frame index (4 bytes a
    frame, 0.55 MB per hour) — sized to the frames, not the file, and a damaged frame count cannot size it (Addendum 54).
    For a moment at load also the check that a write-back would change nothing it holds (Addendum 58's second review S6):
    the DAT and the EXT held at once with the rewrite of one of them, about 1.7 MB more per hour of track at most (the EXT
    is ~460 B a second), freed before the track plays (the third review's stick-10). A rewrite that cannot get its memory
    counts as a change: no write-back for that track (the sixth review's stick-2: the check was skipped, and the next edit
    wrote the file back).
    The other player's library copy in `/tmp` is at most 8 MB (D6).
    The cue pre-rolls (Addendum 78 §7, test player 6a): each 0.544 s of the source, one a cue point, 16 at most, so 1.54 MB
    with every slot built on a 44.1 kHz track as before, and up to 0.14, 1.81 and **5.15 MB more** on a 48, 96 and 192 kHz
    track (6.69 MB with every slot on a 192 kHz one); freed with the track. Since test player 6f (FINDINGS Addendum 85; DECISIONS
    Q199, Q203) the CUE point and each hot cue (nine points at most) also keep 4 s before the point, at most 192,000 frames (750
    KiB: 4 s at 44.1 and 48 kHz, 2 s at 96 kHz, 1 s at 192 kHz), only for points that are set, built by the decoder when it is
    idle and freed when the point goes. Measured with the CUE point and all eight hot cues set and every part built (the 32-bit
    sim, every page written; the container's memlock limit left no room to lock them): **+6,244 kB** on a 44.1 kHz track and
    **+6,792 kB** at 48, 96 and 192 kHz (rss 18,704, 20,236, 21,172 and 23,008 kB against test player 6e's 12,460, 13,444, 14,380
    and 16,220 kB); the gate's real-track sessions, whose tracks hold two hot cues each: the BEAT SYNC session +1,436 kB, the LINK
    session +784 kB (the same builds, 6e's and 6f's).
    Since test player 6f2 (FINDINGS Addendum 86 §2, §12; DECISIONS Q217, Q218, a development player) the part from the CUE point and from
    each hot cue on is longer at 44.1 and 48 kHz: 2 s as 6f2 was first built, **1 s since DECISIONS Q218** (2026-12-05: 44,100 and 48,000
    frames, 180,224 and 192,512 B each, page-rounded, where the pre-roll's were 98,304 and 106,496 B), the pre-roll's 0.544 s above 48 kHz
    (Q144) and for the memory cues; the decoder gives a slot that holds no point the pre-roll's size back at its next idle step, so once
    idle a longer part exists for each of the nine points at most (`preroll_test` [11] moves hot cues about 40 times and never finds more
    than nine; since release A60's fourth step also with the decoder run after any one of the main loop's stores, [12]: before, a point's
    kind stored after its slot's invalidation let a build in between keep the old size for good, up to six more 1 s parts, its review's
    low L1). Measured as 6f's were (the CUE point and all eight hot cues set, every part built; the 32-bit sim, unlocked, every page
    written): **+716 kB** at 44.1 kHz and **+752 kB** at 48 kHz against 6f (rss 19,424 and 20,992 kB against 18,708 and 20,240; the 2 s
    store +2,264 and +2,440), unchanged at 96 and 192 kHz (21,168 and 23,008 kB). The gate's two real-track RAM sessions, unlocked (the
    CUE point and two hot cues in each; three runs each): **+244 kB** (BEAT SYNC, 14,304 → 14,548 kB) and **+244 kB** (LINK, 14,076 →
    14,320 kB); the 2 s store gave +758 and +760. On the gate VM, locked, 6f measured 14,772 and 15,268 kB at their peaks, and 6f2's
    development run there (2026-12-06; `work/tp6f2/patches/dev_tp6f2_gate.txt`) **measured 15,016 kB of the BEAT SYNC leg's 15,360 (344
    kB spare) and 15,524 kB of the LINK leg's 16,384 (860 kB spare)**, as expected (15,016 and 15,512; the 2 s store about 15,536:
    over, which Q218 answered). Release A60's fourth step adds a word and a function to the player (its review's lows L1 and L2),
    nothing that holds memory.
    The jog recorder (Addendum 78 §2, test player 6a), only while `/tmp/mdj_jogrec` exists: its block, **1.5 MiB**
    (131,072 records of 12 B, mapped by the main loop when the flag appears and so locked), and the file it writes when the
    flag goes, up to 1.5 MiB more in `/tmp` (RAM) until it is fetched and removed or the unit is switched off. The per-frame
    record (Addendum 85, test player 6f), only while `/tmp/mdj_framerec` exists: its ring, **512 KiB** (8,192 records of 64 B,
    mapped by the main loop when the flag appears and so locked), and the file it writes when the flag goes, up to 512 KiB more
    in `/tmp`. Since test player 6f's check (FINDINGS Addendum 85 §11, its low 4) **the two recorders never record at once**: a flag
    that appears while the other records waits, said once in the log, and its recording starts at the first look after the other has
    stopped (`app_rec_gate`; the jump plan's second part tests it): their part is at most 3.5 MiB (one ring and its file as it is
    written, 3 MiB for the jog recorder's, and the other's file not yet removed, 0.5 MiB), not 4 MiB. Since DECISIONS Q211
    (2026-12-04; FINDINGS Addendum 85 §12) **neither records while the track loaded is above 48 kHz**, and since DECISIONS Q220
    (2026-12-05; FINDINGS Addendum 86 §13) **above 44.1 kHz**, 48 kHz too: a recording under way stops at the first look after such a
    track loads (every 100 ms), as when its flag goes (its file written whole, its ring or block unmapped), and a flag waits, each said
    once in the log ("jogrec: paused: a 48000 Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)"); recording starts at the
    first look with the track at 44.1 kHz or below, or none loaded (`app_rec_gate`; the jump plan's second part tests it). Playing is
    unchanged.
    **The worst case, in MiB, counted once** (the check found the old count mixing MB with MiB and holding the LINK session's own two
    hot cues twice): the LINK session at the gate's bound, 16 MiB (16,384 kB; it holds its track's window and its own two hot cues'
    parts, +784 kB; 6e measured 14,632 kB locked, 6f about 15,416); the other seven of the CUE point and eight hot cues, each
    708,608 B before the point and 98,304 B from it at 44.1 kHz (5.39 MiB); the other player's library copy in `/tmp` while its parse
    runs (at most 8 MiB, `MDJ_LINK_PDB_MAX`; removed when the parse ends); the recorders, 3.5 MiB. On a hi-res track the window (up to
    0.89 MiB more than a 44.1 kHz track's), the parts from the point on (each 106,496 / 212,992 / 421,888 B at 48 / 96 / 192 kHz) and
    the before parts (770,048 B each) grow. Of ~35 MiB, for the seconds a LINK library loads while every hot cue and the CUE point are
    set (arithmetic from the code's sizes and the gate's bound, not measured):

    | the track | 44.1 kHz | 48 kHz | 96 kHz | 192 kHz |
    |---|---|---|---|---|
    | without a recorder (no ring, no file) | 29.4 | 30.9 | 31.8 | 33.6 |
    | with a recorder (3.5 MiB) | 32.9 | 34.4 | 35.3: over | 37.1: over |
    | since Q211 | **32.9** (2.1 to spare; 1.6 before the guard) | **34.4** (0.6 to spare) | **31.8** (paused); 33.8 with both recorders' files left in `/tmp` | **33.6** (paused); 34.1 / 35.1 / 35.6 with the per-frame record's / the jog recorder's / both files left in `/tmp` |
    | since Q218 and Q220 (test player 6f2) | **33.6** (1.4 to spare); 30.1 without | **31.6** (paused, Q220); 33.6 with both files left | **31.8** (paused); 33.8 with both files left | **33.6** (paused); 34.1 / 35.1 / 35.6 with the per-frame record's / the jog recorder's / both files left |

    Above 48 kHz (since Q220 above 44.1 kHz) no ring or block is mapped; what can stay is the file of a recording that ended, kept in `/tmp` (RAM), fetched or not,
    until it is removed or the unit is switched off: up to 0.5 MiB the per-frame record's, 1.5 MiB the jog recorder's. At 192 kHz that
    is within the budget with the per-frame record's file (34.1: the coming session's recorder), at it with the jog recorder's (35.1)
    and **over by about 0.6 MiB with both (35.6) unless they are removed** once fetched (`rm /tmp/mdj_jogrec.bin
    /tmp/mdj_framerec.bin`): Sander's decision of 2026-12-07 (DECISIONS Q229): Claude deletes both right after each fetch, as its session rule (FINDINGS Addendum 85 §12). For at most one look after such a track
    loads, a recording under way still holds its ring or block: the track's window and its parts from the point on are there, no before
    part yet (the decoder builds those only when idle, after the window's whole ahead and every part from the point on; AUTO CUE's scan
    at the load runs before the cue points are registered), about 30.5 MiB at 192 kHz. The recorders are for Claude's test sessions,
    never for sets.
    **Since test player 6f2** (FINDINGS Addendum 86 §2, §11-§13; the same count, the LINK session's own two hot cues' growth included).
    As first built, its parts from the point on at 2 s gave at 44.1 kHz 31.6 MiB without a recorder and 35.1 with one, at 48 kHz 33.3
    and 36.8: over (Q218 and Q220 answered it). **Since DECISIONS Q218 (the 1 s store) and Q220 (no recording above 44.1 kHz)**: at
    44.1 kHz **30.1 MiB without a recorder, 33.6 with one (1.4 to spare)**; at 48 kHz **31.6, the recorders paused** (32.1 / 33.1 / 33.6
    with the per-frame record's / the jog recorder's / both files of earlier recordings left in `/tmp`); at 88.2 and 96 kHz 31.6 and 31.8
    (33.6 and 33.8 with both files left); at 176.4 and 192 kHz unchanged, 33.3 and 33.6 (with the jog recorder's file left 34.8 and 35.1,
    with both 35.3 and 35.6: the files left above, removed after each fetch: Q229). For at most one look after a 48 kHz track loads, a
    recording under way still holds its ring or block, the new track's before parts not yet built: about 28.5 MiB.
  - Every thread has an explicit 256 KiB stack (`mdj_thread.h`; musl's default from zig's binaries is 8 MiB, and the
    two threads started before `mlockall` pinned theirs whole). The deepest stack measured is 57 KB (90 KB in an earlier
    build of Addendum 54 that stacked two large frames); the gate measures every build. Since test player 6a the 1 ms
    reader is a fourth such thread on the unit (256 KiB of stack and its 16 KiB signal stack, started after `mlockall`, so
    locked as it is touched); the gate's RAM sessions run the sim, which never starts it, so their figures do not hold it.
  - Sources above 192 kHz are refused at open (CPU and window arithmetic, Addendum 54).
  - A track is never loaded whole into RAM (the owner's design rule).
  - **Checked by:** `soak_run.py` (the RSS-growth leg, with `MDJ_REAL`); `verify.sh` §7 (with every page locked: a
    40-minute MP3 within 1 MB of a 12-s one; with `MDJ_REAL` the BEAT SYNC session ≤ 15 MB and the LINK session ≤ 16 MB),
    §5 (no `pthread_create` outside `mdj_thread.h`; `src_test` [mp3 index] and [rate cap]), §8 (every stack painted
    under qemu-arm stays under half of its 256 KiB).
- **D5. The real-time audio thread can't starve the box.** It blocks in the ALSA write every period, and the kernel's RT
  throttle caps it at 95 % anyway (Addendum 30). It never calls malloc or free: zig's malloc takes a spin lock, and on
  the one core a real-time thread spinning on a lock a lower thread holds would stall until the throttle let that thread
  run — its buffer is static (Addendum 55, second review). The start trampoline of `mdj_thread_start` maps the thread's
  signal stack and frees its boot record before `audio_thread()` runs and turns SCHED_FIFO (Addendum 58 review F30).
  **It never prints** (release A59, FINDINGS Addendum 82 §3): musl locks stderr for each call once a second thread exists,
  a lock with no priority inheritance, so a lower thread caught inside a print could hold the audio thread up (test player
  6c's report, Addendum 80 §6). Its lines, and `mdj_audio.h`'s and the device guard's when it makes them, go through a
  single-producer, single-consumer ring (`mdj_aulog.h`: formatted there with `vsnprintf`, whose FILE is its own with no lock;
  no allocation, no system call) that the main loop writes to stderr; a full ring drops the line, counted, and never waits.
  Since test player 6g (DECISIONS Q199's second item; FINDINGS Addendum 90 §2; a development player) **nothing is printed with
  the deck lock held** either: `mdj_player.c`'s lines to stderr made by a thread that holds it through `app_mx_lock` (the main
  loop's; the audio thread says nothing there) go into a buffer (`vsnprintf`) and out after the lock is let go (`app_mx_unlock`),
  so the audio thread never waits on stderr's lock through the deck lock; `lockalloc_test` counts every stdio call made under the
  lock, none (its [7], every `--sim` session, where the sim runs the reader's step on the main thread). The 1 ms reader takes the
  lock with its own trylock (`mdj_reader.h`, outside those wrappers), and until 6g's fix round only a lexical leg, which reads no
  callee, stood for it (its independent check's L6). Since then (FINDINGS Addendum 90 §11) it **never prints at all**: a line its
  thread says through `mdj_player.c`'s fprintf is not printed, only counted (no stdio and no system call on that thread), and the
  main loop says how many (`app_rd_say`); `rdmain_test` [7] counts every stdio call on the reader's thread at run time — its step,
  the deck-only keys a feeder made it act on and their callees, and each deck-only key acted on as the reader acts on one, from
  four states of the deck — none. Not covered: a stdio call other than that fprintf on a path no test drives.
  Since test player 6g the CDJ's audible pause runs in its render too (`mdj_deck.h`'s `mdj_stut_loop`: integers on a copy of
  the clock, the window's frames read only where it holds them, no lock, no allocation, no system call, no print).
  Since test player 6f2 (FINDINGS Addendum 86 §3, §5; a development player): the silent stop runs in its render (`mdj_engine.h`:
  integers, the window's base and length read as the decoder publishes them, no lock, no allocation, no system call, no print); and,
  only while a per-frame record runs (`/tmp/mdj_framerec`), once a second, after it has let the deck lock go, it reads its own CPU time
  and context switches (`app_fr_ru`: `getrusage(RUSAGE_THREAD)`, 77 in 2.6.31's table, already the main loop's and the decoder's; no lock
  taken, nothing allocated or printed; plain stores into words of its own). The 1 ms reader does the same in its loop's tick, after it
  has let the deck lock go (never under it).
  **Since test player 6f2 the decoder frees memory the audio thread reads without a lock** (its check's low L1; FINDINGS Addendum 86
  §14): the buffer of a cue slot it resizes for the 1 s store (`mdj_pcm_aft_size`), only after the main loop has invalidated the slot.
  A render that checked the slot's state just before that invalidation still reads the buffer, within that render (no pointer is kept
  from one render to the next). That is safe only because the audio thread runs SCHED_FIFO on the unit's one core: no ordinary thread —
  the main loop that invalidates, the decoder that frees — runs inside one of its renders. Until release A60's fourth step
  `thread_prio_audio` ignored a refused SCHED_FIFO (the sim, a run without root; the unit's player runs as root, and the probe's
  `sched_fifo` line reports what the unit's kernel grants); without it, or on more than one core, a render could read freed memory (the 1 s part, 176-192 kB, is likely a
  mapping of its own, unmapped on free: a fault, not stale samples). Before 6f2 a slot's buffer was never freed while its window lived.
  Said in the code (`mdj_pcm.h`: `mdj_pcm_aft_size`, `mdj_pcm_cue_taps`, `mdj_pcm_span1_inline`; `mdj_player.c`: `thread_prio_audio`).
  **Since release A60's fourth step (its review's low L2; FINDINGS Addendum 87 §16) that reliance is checked, not assumed:**
  `thread_prio_audio` keeps the kernel's answer in one word of the audio thread's (`g_au_fifo`: 0 not asked yet, 1 granted, the
  refusal's error negated; a plain store, nothing else on that thread), the device's decoder thread gives its window that word
  first (`dec_thread`: `w->rt`), and `mdj_pcm_aft_size` gives a slot a buffer of another size, freeing the old one, only while the
  word is 1. Refused, or not known yet (a track named on the command line loads before the audio thread has asked), no buffer of
  a cue slot is freed or replaced while the window lives: the CUE point's and the hot cues' parts stay the pre-roll's 0.544 s, as
  before 6f2. The main loop says a refusal once, after taking the audio thread's lines (`app_au_rt_say`: "audio: SCHED_FIFO 50
  refused (...): the cue parts stay 0.544 s, no buffer it reads is freed (SAFETY D5)"); the audio thread itself says nothing. The
  sim (one thread renders and decodes) and the tests leave the word unset and resize as before. Not covered, as before: the
  kernel's RT throttle cutting a render short when the real-time threads overrun 950 ms of a second (the audio is failing then
  anyway), and more than one core (not this unit's); the deferred free the review offered (a buffer retired until the audio
  thread's per-period count has moved) was not built: the room (902 B to spare in the player test image after this step) and
  the memory a retired buffer would hold past D4's count weighed against an exposure that only an overrun leaves.
  **Checked by:** `tests/preroll_test.c` [13] (the window's word not 1, not asked yet and refused: no buffer of a cue slot freed,
  frees counted, while hot cues are moved and deleted; granted: resized as before), `tests/aulog_test.c` [2] and [5] (the player's
  own `thread_prio_audio` with its request granted and refused by the stand-in: the word, no stdio and no allocator call on that
  thread, the main loop's line once) and `verify.sh`'s leg on the priorities (the source: `thread_prio_audio`'s store, `dec_thread`
  giving the window the word, the main loop's call); no test runs the decoder against the real audio thread (as before 6f2).
  **A second real-time thread** (test player 6a, a development player: FINDINGS Addendum 78 §1, §11, §12): the 1 ms reader
  of `/dev/keyb` runs SCHED_FIFO 40 (`MDJ_RD_PRIO`), below the audio thread's 50 (`MDJ_AUDIO_PRIO`; the build asserts it)
  and above every ordinary thread, under the same rule: it never allocates, never prints (but the sim's trace) and takes
  no lock but the deck lock, which it holds for its step only, never across a system call (the device read before it, the
  LED record after it); it sleeps every period — 1 ms while the jog is touched or turning, 4 ms otherwise since test player
  6b (DECISIONS Q160; FINDINGS Addendum 79 §2) — so the RT throttle caps it anyway. Since test player 6b its step and the
  audio thread's render also work out the jog's nudge (`mdj_nudge.h`, Addendum 79 §1): integers only, no allocation, no
  lock, no system call (the main loop alone reads the level's file in `/tmp`, RAM). It never waits for the deck lock
  (the guard, DECISIONS Q157): it tries it, and when another thread holds it the period is skipped — since test player 6g
  (DECISIONS Q200's fourth item; FINDINGS Addendum 90 §7) with the device read first, that record kept whole with its read's
  time for the first period that gets the lock and no other read meanwhile (before, the device was not read) — which loses
  nothing a reader that waited would have read (the driver adds the jog's and the knob's counts up until a read
  clears them and latches a key's word for 30 ms from a read that reports it; a press that begins and ends between two reads
  is seen at no cadence: FINDINGS Addendum 78 §12.1, Addendum 82 §2), so it never lends its priority to the main loop by
  priority inheritance. With `/tmp/mdj_noreader` there as the
  player starts it is not started (DECISIONS Q147). **No thread allocates or frees while it holds the deck lock**, since
  release A59 (Sander, 2026-11-13, 2026-11-14 and 2026-11-30, DECISIONS Q49, Q57, Q196; the ninth review's player-1,
  FINDINGS Addendum 58 §6 and §19, fixed in Addendum 82 §10): before, the main loop freed and allocated under it (a load's
  unload, the LINK library's swap, the stick's removal, the playlist's index), and, should an ordinary thread have been
  preempted inside zig's spinning allocator lock just then, the audio thread, waiting on the deck lock, lent its priority to
  a main loop that spun until the RT throttle let the holder run: a stall of 1.1–2.2 s on a model, rare, recovering by
  itself, never a brick. Now each is done with the lock let go. The 1 ms reader's guard (above: the lock tried, never
  waited for; DECISIONS Q157) stays. **Checked by:** `tests/lockalloc_test.c` (`verify.sh`, after §9: the player with its
  deck lock and its allocator calls counted per thread, the paths one by one and whole sim sessions, the real stick's
  LINK, USB and button sessions among them, in the four builds: no allocator call under the lock); `verify.sh` §5 (no allocator
  call in `audio_thread`'s own body: the leg is lexical, so an allocating callee would pass it; a symbol build of the
  player reaches no allocator from `audio_thread`, the ninth review's player-3); for the reader, the legs after §9 (test
  player 6a): no allocator, no stdio but the sim's and no `pthread_mutex_lock` in the bodies of `app_rd_step`, `app_reader`
  and `mdj_rd_loop`, and no allocator or stdio in `act_key`'s cases for the deck-only keys (lexical as the audio thread's:
  a callee is not read); the deck-only list pinned exactly; `MDJ_RD_PRIO` below `MDJ_AUDIO_PRIO`; `reader_test` [10]-[12]
  (no device call under the lock, the guard on a stand-in device and driver, also under ThreadSanitizer); `rdmain_test`
  (the player's own reader thread beside its main loop's functions, under ThreadSanitizer too; since release A59 no allocator
  call on the reader's thread, counted at run time; since test player 6g's fix round no stdio call either, [7]); for the audio
  thread's prints, since release A59, `aulog_test` (the player's
  own `audio_thread` on a stand-in PCM: no stdio and no allocator call on its thread, counted at run time; its ring under
  ThreadSanitizer) and a check of the source (no stdio print in `audio_thread`'s body, lexical; the routing and the main loop's take).
- **D6. The LINK port (Addendum 53): running-kernel state, a read-only service.**
  - The player configures the LINK interface only through `SIOCSIFFLAGS`/`SIOCSIFADDR`/`SIOCSIFNETMASK`/`SIOCSIFBRDADDR`
    on a socket: UP, and a 169.254.x.y/16 address from its MAC when nothing else gave it one within 3 s. That is state of
    the running kernel, gone at power-off: no file, no `/proc` or `/sys` write, no configuration the stock app reads.
    An address that DHCP (`mdj_netd` with `MDJ_NET`) or anyone else set is left alone. Besides those it only reads the
    interfaces' state: `SIOCGIFFLAGS`, `SIOCGIFHWADDR`, `SIOCGIFADDR`, `SIOCGIFBRDADDR` and, since the first test player,
    `SIOCGIFCONF` (every address, so that its own packets from another of its addresses are known: FINDINGS Addendum 82 §2),
    each on the brick audit's list of the requests on-unit code may name (`IOCTL_REQUESTS`, rule R5).
  - The file service (TCP 7011) only reads, and only the stick's `Contents/` and `PIONEER/` trees (the music, the
    rekordbox export and analysis, the artwork; the folder names in any case, as FAT has them): never a file in the stick
    root or in `MDJ/` — not `MDJ_NET`, whose first line is the LAN shell's token (E1), not the markers, the keymap, the
    settings or the diagnostics (Addendum 53 review, finding 1). No `..` component, no absolute path; the path is judged
    where it really is (`realpath`, so a link inside `Contents/` pointing at `MDJ_NET` is refused); regular files only,
    opened `O_RDONLY`; 4 connections, 256 KB per read, every reply written by a deadline (a client that does not read is
    dropped), a silent connection dropped after 30 s; "no stick" while the stick is out. It never serves the rootfs or
    `/tmp`.
  - It has no token: like Pioneer's LINK, anyone on the cable — or on a LAN reached through the port — can read the music
    on the stick. `link_share=0` in the settings turns the service off (BEAT SYNC still works).
  - Beacons (UDP 7010) can change nothing on a receiving unit but its sync state (who is master, who follows); a datagram
    that is not exactly a beacon, a ping or a pong of the right length is dropped.
  - The client side cannot hammer a peer that refuses, nor be held by one that trickles: a broken read backs off 50 ms,
    doubling to 1 s, before it asks again; every request has a deadline — 1 s plus its bytes at 128 KB/s — inside its
    reads; a size the 32-bit readers cannot hold is refused; a peer silent for 3 s is not loaded from. The library fetch
    runs off the main loop (finding 4); a remote track load runs on it like a local one, with AUTO CUE's scan of a remote
    track held to a 2.5-s budget: at the slowest pace the deadlines allow, a load took 4.0 s (measured; 72.8 s before the
    budget) — never the watchdog's minute. The other player's library copy in `/tmp` (RAM) is at most 8 MB and complete or refused, and
    the parser reads any pdb a page at a time, so no library is ever held or locked whole in RAM (second review, C and D;
    third look).
  - The hand-over flushes only stdout and stderr: `fflush(NULL)` would wait for a FILE that a LINK read holds (second
    review, B). The hand-over file is written before anything else anyway, so even a stuck shutdown ends in the stock app.
  - **Checked by:** `brick_audit.py` R5 (those four requests and their three read-only twins are the only new ioctl names)
    and R7 (`/sys/class/net` only read); `link_test.c` (the path rules — `MDJ_NET`, `MDJ/` and a link to the root
    refused, `PIONEER/`, a lower-case `contents/` and a name with dots served — the backoff, a trickling peer, a client
    that does not read, the size cap; under ASan and TSan); `parser_fuzz.c` (an export with no tracks keeps nothing);
    `syscall_audit.py` (the player's LINK session and `link_test` traced: every call in 2.6.31, none forbidden).

- **D7. Pro DJ Link (Addendum 55): a CDJ's packets, nothing persistent.**
  - The player joins Pro DJ Link on the LINK interface as a player: UDP 50000–50002, bound without port sharing (no
    `SO_REUSEADDR`: a second program on those ports is refused instead of being handed our unicast). It sends only what a
    CDJ sends: the announcement and the three-stage claim of a player number (1–4: the `player_number` setting or the
    lowest free one), a keep-alive every 2 s, a conflict to a device that claims our number, a status every 200 ms
    unicast to each device heard, a beat packet at each of our beats while playing, and the takeover request, the yield
    and the sync control of the tempo-master handoff. A number another device already holds is given up, never shared:
    its keep-alive heard during our claim, or kept up after ours despite our conflict, sends us to the next free one.
    Our status offers nothing to browse — its USB fields say "no media", so no CDJ lists our stick — and the player serves
    no dbserver and no NFS. (Our status does name its track as one from our USB slot, so a CDJ, rekordbox or a Beat Link
    program may ask for its metadata: nothing listens on those ports, the connection is refused and nothing is served —
    Addendum 55 review.)
  - What arrives can change only the sync state — who is master, who follows, the tempo a synced deck plays at (within its
    tempo range) and its phase, and with KEY SYNC on our key shift (to the nearest key Camelot-compatible with the master's,
    at most ±6 semitones; Addendum 57) — and our player number; nothing reaches a file, a setting or the stick. Every datagram is
    parsed against its own length (every truncation of every packet and 20000 random datagrams under ASan in the gate),
    at most 32 a port per pass of the main loop.
  - The beat thread is an ordinary thread, not real-time: it blocks in `select` on a pipe, and on a kernel without
    high-resolution timers reads the clock for at most one tick (≤ 10 ms) before a beat. It cannot starve the audio
    thread (SCHED_FIFO) nor hold the main loop; the device's hand-over exits without waiting for it. It blocked in `ppoll`
    until test player 4 (FINDINGS Addendum 75): the box's kernel has no ppoll (syscall 336 is `sys_ni_syscall` there), it
    returned at once, and the thread never slept — ~60 % of the CPU, the niced decoder starved and the sound stuttered,
    though the audio thread was not. Since then a wait that fails or returns before its time is followed by a sleep of up to
    1 ms, whatever the call did, and the decoder runs at nice -5 while it is short of its margins (`mdj_decprio.h`: its near margins
    until test player 6d, 4 s ahead and 7 s behind since then, FINDINGS Addendum 81 §3; since test player 6f2 by default rule U's, under
    1 s ahead and, while REV or SEARCH plays backwards, 7 s behind, FINDINGS Addendum 86 §1, §14).
  - `prolink=0` in the settings keeps the player off Pro DJ Link entirely: no number, no packet on those ports (BEAT SYNC
    then has nobody to follow; the LINK browse between MDJs still works).
  - **Checked by:** `deck_test.c` (the KEY SYNC shift, `mdj_key_sync_shift`); `prolink_test.c` (the codec, every truncation, random datagrams, the claim on a simulated network, every
    packet of 18 hardware captures — CDJ-2000nexus and DJM-2000nexus: what we read of other models rests on the analysis); `plnet_test.c` (no port sharing; ASan, TSan with no suppression); the network
    session in two namespaces against a CDJ stand-in (`prolink_interop.py`: native, ThreadSanitizer, and the image's ARM
    binary under qemu); `beatwait_test.c` (test player 4: ppoll failing as on the box, the wait failing or returning at once;
    the thread's CPU and its waits counted); `decprio_test.c` (the decoder's two levels on one CPU); `syscall_audit.py`
    (`plnet_test` and that ARM session traced: every call in 2.6.31 less the 30 slots the stock kernel leaves empty, ppoll
    among them, since test player 4; none forbidden); `brick_audit.py` (no new ioctl).

- **D8. The panel driver's buffer (`/dev/fbuf`, Addendum 74): one mapping of one screen, on pinned lines only.**
  - The control driver (`modexample.ko`) keeps a frame buffer of its own, fb1 (0x40000 B), behind the node `/dev/fbuf`
    (device3, char 252:0, single-open). Its mmap maps physical memory from the start of fb1 for whatever length is asked,
    with no check and whatever the offset: longer than 0x40000 B it reaches the memory after fb1, and about 1 GB on the
    SoC's registers (OCOTP's fuses, the NAND controllers, POWER, the RTC's persistent bits). That is the only brick path
    there, and only through a length our code passes. Its one ioctl, 0x4004E800, flips the panel between fb0 and fb1
    (HARDWARE-ABI).
  - The player uses it as the stock app does, on the terms of Sander's decision of 2026-11-16 (DECISIONS W31, Q97; the
    third test player): `mdj_fbuf_open` opens the fixed path once (`O_RDWR|O_CLOEXEC`; no option or setting names
    another), after the start hand-over check and only while it holds `/dev/keyb` (the stock app holds the node for its
    whole life); refuses the node unless its descriptor passes the device guard (C1) and is char 252:0, and fb0 is the
    kernel's (char 29:0, one page of 480x272 RGB565); normalizes the state it inherits (one flip, at least 100 ms, then the
    mmap, whose resync leaves the driver's record and the panel on fb0 from any start); maps it exactly once,
    `mmap(NULL, 0x3FC00, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0)`, the length a literal in that one line; keeps the
    descriptor open while mapped. Any refusal or failure on the way falls back to the copy to fb0, D1's pan included.
  - While it is mapped: fb0 is never panned (`mdj_fb_pan`, the code's one FBIOPAN_DISPLAY, refuses); no store reaches a
    buffer before the settle after the flip that hid it (`mdj_fb_backbuf`: at least one refresh of the panel; 40 ms, or one
    measured refresh + 2 ms, below); nothing reads either buffer back (the active loop's tint is applied as its pixels are
    written); the flip goes only to its own node, never to `/dev/keyb` and never through `mdj_out_ioctl` (C5).
  - The panel's refresh, measured at the start (test player 5, FINDINGS Addendum 76 §15; Sander's decision of 2026-11-21,
    DECISIONS Q130) and, when the rule refused it, again while no track plays, in the first 5 minutes only (test player 6e,
    FINDINGS Addendum 84; Sander's decisions of 2026-12-01 and 2026-12-03, DECISIONS Q202, Q205). The stock kernel's FBIO_WAITFORVSYNC (0x40044620, Freescale's `mxsfb_ioctl`: HARDWARE-ABI) sleeps until
    the LCDIF's next VSYNC edge, at most 10 ticks (0.1 s), with the controller's VSYNC interrupt enabled and disabled again on
    every way out; it writes nothing that outlasts the call. `mdj_fbuf_open` makes it right after the one mapping and
    before the audio thread: on fb0's descriptor (checked to be the kernel's, char 29:0, and only while fb1 is mapped), with
    a pointer to 0, at most 12 times back to back, the first answer that is not 1-10 (a timeout, a signal, a refusal, a 0)
    ending it; never per frame, at the hand-back or in the copy. Since test player 6e also `mdj_fb_refresh_pass`, when all 12
    answered but the rule refused the ten: from the main loop, once a frame right after its flip (no flip can come during its
    waits), only while no track plays (`mdj_deck_still`: no deck playing, scratching, coasting, ramping or in a backspin, nor
    searching or in SLIP PAUSE) and none has for 1 s, the first 5 s after the start's measurement, each next 5 s after a refused
    one, and none later than 300 s after the start's measurement (Q205: by the loop's time and by the clock read just before
    the pass; then the retries end for the run, the 40 ms pace kept, one line says so; and since test player 6f no set is judged
    after it either, so the pace never switches after the 5 minutes: a set whose last pass began before the limit is dropped at
    the look after it); a pass is at most 3 waits back to back
    (one refresh counted), the first answer that is not 1-10 ending it and every retry after it, and holds the main loop at
    most two refreshes + 1 ms + a wake-up (at the first unit's 18.68 ms about 38.5 ms with the unit quiet, about 47 ms with
    it busy, its waiter up to 10 ms late as at power-on: refresh_retry_test [3]), never the deck lock, so the audio thread and
    the 1 ms reader never wait for it; a pass's refresh counts only once the next look finds no track played and no transport
    key pressed since the look before it (a PLAY landing during a pass, a CUE tap between two frames: the set dropped), and ten
    passes are judged as one set by the same rule. A
    flip between passes touches only NEXT_BUF and the driver's record (`device3_ioctl` calls no kernel function but `printk`), the
    wait only the LCDIF's VSYNC interrupt enable and the driver's count. A clean measurement, by Sander's rule of 2026-11-22
    (DECISIONS Q136; test player 5.1, FINDINGS Addendum 77: the 10 intervals after the second wait at most 2 ms apart and
    every one within 15-25 ms; the boot stream's 19.116 ms only a sanity check in the log), sets the settle to one refresh,
    their median, + 2 ms (20.7 ms at the first unit's measured 18.68 ms) and the main loop's frame gate to 33.3 ms, a
    retry's from the next frame on (the settle a flip already made waits for is the panel's, whenever it was measured);
    anything else keeps 40 ms each. (Test player 5 took a measurement only within 2 % of 6,372 µs times a divider from 2
    to 6, its intervals 10-45 ms and at most 3 ms apart, which refused the first unit's 18.68 ms.)
    *Why it is safe:* the wait is bounded (0.1 s), interruptible and leaves no state; a wrong measurement that still passed
    the checks could only make the settle too short, a torn frame, never a frozen or a dark one, and the rule keeps even that
    out of reach: with the ten within 2 ms the settle is at least the slowest refresh measured, and at least the true
    refresh unless the wake-ups drifted by more than 10 ms over the measurement (a tick; every fault the waits can show, an
    edge missed, an early return, a clock in 10 ms ticks, puts one of the ten 7.5 ms or more off); the worst the unit has not
    shown either way, an interrupt that cannot be cleared, would freeze the whole unit, not just the player (the core held
    by the interrupt), until a power-cycle with the stick removed or its development player taken off (the "reboot the player"
    class Sander accepted, W31): at the start's measurement (seconds after the player starts, once the stick is mounted) and,
    since test player 6e, also on a retry, so in the first 5 minutes after that measurement (Q205's limit), between tracks while
    nothing plays on this unit, until a retry is taken — a pass begun while nothing plays can run on into a track started during
    it, that one pass, about 40-60 ms; nothing is written to NAND, MTD, fuses, the RTC or the clocks (C1-C4), nothing
    persistent: no brick. A retry's waits are the start's own kind (the unit has answered them in every session since test
    player 5), made only while no track plays, and judged by the same rule: a retry's pass counts one refresh from two waits in
    the same pass, so no drift accumulates over the ten, and a first wait taken for an edge counts a part of a refresh 1 ms or
    more short of it, which the spread refuses or, when at least one of the ten is a whole refresh, the 2 ms margin covers: a
    settle short of the refresh practically never (all ten misread with like delays could make one; none in the test's 2,000
    retries), and a short settle can only tear a frame, never darken or freeze the screen.
  - Every exit of the device path goes through `app_shutdown` (the clean stop on SIGTERM or SIGINT, the hand-overs 42 and
    43): `mdj_fb_hand_back` leaves fb0 on show with the driver's record agreeing (when fb1 was on show, the frame on show
    copied into fb0 and flipped once more), then unmaps and closes the node. A crash or a kill leaves a state the next mmap
    of the node repairs: a stock app's, which then draws its frames in phase, or our own next start's normalization.
  - *Why:* with the length fixed and pinned, the worst the two buffers can do is a wrong or frozen picture until a restart,
    which Sander accepted (W31); no other length, no computed length and no second mapping can pass the gate.
  - **Checked by:** `brick_audit.py` R9: the node's path only in the one open line; its descriptor only on its pinned lines
    (so it is never copied, duplicated or passed on); every mmap in the code anonymous or one of two pinned lines, the
    panel driver's with the literal 0x3FC00 and offset 0, and mmap only ever called (no pointer, no alias); no mremap; the
    flip's number only in its `#define` (R5 refuses it
    anywhere else) and its name only there and in the pinned wrapper; makedev(252, …) only in the device check, and a
    mknod of char 252 (a script's or a C string's, its numbers as the box's BusyBox reads them) only on the checker's one
    pinned stock-parity line, the node cdmp_next makes at its start (since Fable's second opinion on A59);
    FBIOPAN_DISPLAY only in the pinned pan line; since test player 5 FBIO_WAITFORVSYNC's number only in its pinned assert
    (R5 refuses it anywhere else, the keyb block included), its name only there and in the pinned wrapper (fb0's
    descriptor, only while fb1 is mapped, a pointer to 0), the wrapper's name only there and on the measurement's one pinned
    line (at most 12 waits, the first failure ending it) and, since test player 6e, on a retry pass's one pinned line (at most
    3 waits, the first failure ending it); each pinned line exactly once. Its 27 plants among the selftest's
    209 (24 caught by R9, 3 by R5), and the 19 of test player 5 for the refresh's wait (12 by R9, 7 by R5): a second call
    site and a second call of the wrapper (a wait every frame), a second wrapper, the pinned wrapper and the pinned
    measurement repeated, the wait on the keyb descriptor, through `mdj_out_ioctl` and through `syscall()`, its number in
    hex, in decimal and in the keyb block, its asserted number edited, the wait sent to the panel driver's node, the
    wrapper's request made a blank, a blank added beside the wait on its line, its guard removed, its argument NULL, more
    than 12 waits, and going on past a failure; and the 4 of test player 6e for a retry's pass (R9): the pinned pass
    repeated, made from the player, more than 3 waits a pass, and going on past a failure.
    The first 27: twice the length, a length from a variable, an offset, a second mapping of the descriptor, the pinned mapping line
    repeated, the descriptor duplicated, a shared mapping of another descriptor, the path from the environment, from an
    option, pieced together and opened a second time, the flip's name to the keyb wrapper and on the keyb descriptor, its
    number on the keyb descriptor and in the keyb block, its define repointed (R5), the flip sent to fb0's descriptor, a
    pan of fb0 outside the pinned line and the pan's guard removed, another node made for the device, the path in a boot
    script, an mremap, mmap behind a macro alias, the device check loosened (R1's three more, for C4: mxs_viim by path, its
    alias, its number). Since Fable's second opinion on A59, five more by R9: a node made for the device by mknod in a boot
    script, by `u` with a leading zero in the add-on block and from a C string, and the checker's pinned stock-parity line in
    another file and with more on it (and R1's six more, for C1 and C4: mxs_viim's numbers and the MTD major in other C
    spellings, a char node by `u` and numbers with leading zeros in a mknod).
    What R9 does not see (a number built by arithmetic, a path built from pieces that do not name it) is in its docstring.
    `display_safety_test.c` [8]: the node and the LCDIF modelled (the record, NEXT_BUF, the panel latching it at each
    refresh): the normalization from all 8 states of record, NEXT_BUF and panel at 4 phases of the refresh, and why each of
    its steps is needed; 40 frames each at a 60, 31 and 25 Hz refresh, upright and turned, never drawn into the buffer on
    show or about to latch, each shown at the next refresh; the exits (clean with either buffer on show; a crash with fb1 on
    show, right after a flip, inside the normalization; a crash and our next start) each followed by a stock app that shows
    every frame it draws; every refusal leaving the copy as it was; the node and mxs_viim refused as `--fb`. [9]: drawing
    turned equals the upright frame turned, and the tint applied as it is written equals the old read-back, pixel for pixel
    (random frames, and the overview and the detail view with a loop). `devstart_test.py` [8]: the real player's start and
    exit on a stand-in node — never opened at an `MDJ_STOCK` start or a crash in the stick's parse; opened once after the
    hand-over check; one flip, at least 100 ms, the one mapping; no pan; the frame drawn into fb1 turned on 0x0d, the very
    bytes the copy gives; at the exit copied into fb0 and flipped, the node unmapped and closed; a node with another number
    refused, with the copy and its pan as before. Since test player 5, for the refresh's measurement: `display_safety_test.c`
    [8] and [10] against a model of the stock kernel's wait (the VSYNC edge, its status latched since boot, the waiter's
    wake-up): 12 waits on fb0 with a pointer to 0 after the mapping, none in the copy, none once the main loop runs nor at
    the hand-back; since test player 5.1 by Sander's rule (DECISIONS Q136): taken at the first unit's 18.68 ms, 19.116, 15,
    25, 16.67 and 22 ms, with an edge in the first wait's wake-up and with the waiter 0-0.9 ms late, refused with 40 ms for
    a timeout (one wait), a signal, EINVAL, an answer of 0 or 11 (no wait after it), a waiter 0-4 ms late, 14, 26, 12.74,
    31.86, 38.23, 8 and 50 ms panels and at the rule's edges; the rule's worst case (2 ms apart, the wake-ups 10 ms later at
    the second wait than at the twelfth: the settle 0.2 ms over the true refresh; the same at 3 ms, 0.2 ms short, refused)
    and 4,000 random measurements; the normalization's starts on a 32 ms panel (refused) and on 18.68 ms (taken); the main
    loop as it runs at 53.5 and 52.3 Hz and at 15 and 25 ms, the LCDIF latching NEXT_BUF at the VSYNC edge, 4 lines before
    or 12 after it: no frame into the buffer on show or about to be latched. `devstart_test.py` [8]: the real player makes
    exactly the 12 waits on fb0 with a pointer to 0 between the mapping and its first flip, none in the copy, and one when
    every wait times out; it takes the shim's 18.68 ms edges and refuses its 31.86 ms ones (or, on a busy host, finds the
    waits more than 2 ms apart). Since test player 6e, `refresh_retry_test.c` (host, ASan+UBSan, 32-bit, ARMv5) against the
    same model of the wait and of the main loop: no wait while a track plays or after a transport key since the look before, a
    set a track interrupts dropped, a PLAY landing during a set's tenth pass or a CUE tap between two frames too; a pass at most
    3 waits, one whole refresh, at most two refreshes + 1 ms + a wake-up, quiet and busy; ten passes judged by the start's rule,
    its range and spread on the retry's own path too (a waiter 2-6 ms late refused on every retry; a latched first wait 1-4 ms
    late refuses every set, never takes one short); the settle and the gate from the frame after the set is judged, no frame
    into the buffer on show or about to be latched; a timeout or an error final at the start and in a pass; since the
    independent check's fixes (Q205) no pass begun later than 300 s after the start's measurement, by the loop's time or the
    clock, then one line and 40 ms for the run; and a source leg: the main loop's one call, within three lines after its
    frame's flip, the deck and the transport keys' count read under its lock and the waits made with it let go.

### E. Debug access
- **E1. `mdj_netd` runs only when `MDJ_NET` is in the stick root, and serves a shell only with a token.**
  - It hands a root shell to the LAN, so it's for a home network during bring-up only.
  - The first line of the `MDJ_NET` file is the token (surrounding whitespace ignored, at most 255 bytes). The shell,
    the log stream and the files service require `AUTH <token>` as their first line; the beacon stays open (it carries
    no secret). **Without a token the daemon fails closed**: the shell and the files service refuse every connection,
    only the beacon and the log serve (Addendum 50, after its review: an empty marker file must not be an open root
    shell).
  - The token is only as secret as the network: while the stock app runs (observe mode) it shares the stick's root over
    NFS with every host (`ro,no_root_squash,insecure`), so anyone on that network can read `MDJ_NET`. Use it only on a
    network you trust (Addendum 57).
  - Hot-deploy writes only to `/tmp`, in RAM. `PUT` is confined to `/tmp/` by its path (no `..` component) and writes
    through no symlink at the file's own name (a fresh temp file opened `O_EXCL|O_NOFOLLOW`, then a rename): a root
    arbitrary-path write would be as brick-capable as the shell. `O_NOFOLLOW` covers the last component only, so a
    symlinked folder under `/tmp/` is followed; only a root shell can plant one, E2's class, and the daemon's own options
    are not judged either (C1; Addendum 58's sixth review, input-1). An override that crashes 3 times early is dropped
    back to the baked player.
  - **Checked by:** `netd_test.py` (every AUTH edge case, the fail-closed daemon, PUT confinement),
    `netclient_test.py`, `checker_test.sh` (the token reaches the daemon; "NO TOKEN" is logged without one).
- **E2. A root shell (LAN or serial) can brick the unit by hand.** No audit can police typing. Never type:
  - `kobs-ng` with anything but `dump`, `imgverify FILE`, or `extract … FILE` with FILE on the USB stick (extract
    writes to FILE);
  - `flash_eraseall`, `nandwrite`, `nandtest`, `ubiformat`, `ubi*`, `pfiflash`, or any other flash tool in
    `/usr/bin`;
  - Gemini's helpers: `u` runs `kobs-ng -d -v` on a network file (init_main: it rewrites the boot area), and
    `/create_ubi.sh` erases mtd1 (its mount of a volume named `rootfs` always fails). The other one-letter scripts in
    `/usr/bin` (`k`, `k1`, `k2`, `v`, `v1`, `y`, `z`, `c`, …) stop or replace the stock app; leave them alone too;
  - anything that writes to `/dev/mtd*`, `/dev/mtdblock*`, `/dev/mem` or under `/mnt/settings` (`dd of=…`,
    `cat >…`);
  - `regutil ADDR VALUE` (two arguments is a write);
  - `rmmod` of the control driver: `rmmod -f modexample` panics the kernel (the unit reboots), `rmmod -w` hangs
    (Addendum 57);
- **E3. The add-on image (Addendum 50): stock owns the boot; our code is opt-in per boot; the stick is the off-switch.**
  - The only boot-path change is the block appended to `/etc/rc.d/rc.local`, which does nothing but background
    `/usr/bin/mdj_checker.sh` with `MDJ_FROM_RCLOCAL=1`, stdio detached. The stock keep-alive
    (`cdmp_next_checker.sh`, an inittab `once` action) is baked unchanged and starts the stock app on every boot
    unless our checker actively stops it.
  - The checker stops it only in takeover, reached only with a `MDJ_PLAYER` marker and no `MDJ_STOCK`. It finds the
    keep-alive by cmdline (`grep -l cdmp_next_checker /proc/*/cmdline`: not our own script, not `cdmp_next`), and waits
    until it has actually seen it (a `once` action that starts after rc.local). It stops it and `cdmp_next` with SIGTERM.
    Only a match whose parent is init counts as the keep-alive, and while one does, only init's children are stopped: its
    forks, which carry its cmdline until they exec, are left alone, and once it is gone they are init's orphans, stopped in
    the next pass (Addendum 58's second review S22 and its third review: a killed backquote child left the live stock loop
    an empty substitution, and it started a second `cdmp_next` during the update). With no match of init's, every match is
    stopped and none counts as the keep-alive; that fallback still stops forks while their loop lives, the race above, and
    is not reached on the unit, where only inittab starts the loop (its parent is init). The boot emulator's [37b2] runs it
    (Addendum 58's fourth review, boot4-3).
    `cdmp_next` gets SIGKILL once `MDJ_TERM_GRACE` (8 s) has passed since the first SIGTERM, because its handler can
    hang (INIT-9). The checker confirms with two clean passes and never signals pid 1: its kill loop skips pid 1 before
    the update guard and before any kill (`[ "$p" = 1 ] && continue`; Addendum 58's eighth review, boot-6, Sander's
    decision of 2026-11-14). Only the fallback can list pid 1, and only when init's argv holds the keep-alive's string,
    which the stock inittab never gives it but unknown kernel boot arguments could; BusyBox init answers a SIGTERM with
    a reboot. `checker_test.sh` 37m checks it. Before every one of these kills it checks for a stock update: `kobs-ng`
    running, or the last `!!! recovery mode ` line of the kernel log being `!!! recovery mode asserted` (the control
    driver printk()s asserted or deasserted at each FB00 call; one read with a plain `dmesg`: Addendum 58's second
    review, S18 and S3). Either ends the takeover for
    this boot, and the RAM copy of `MDJ/mdj_player` is dropped. If the stock keep-alive is still running, the checker
    exits 0 and leaves it running; it starts neither `mdj_netd` nor the report. If the keep-alive is already stopped, the
    checker runs the stock keep-alive loop itself, without unmounting `/tmp/0`, the stick the update reads. Without an
    `MDJ_PLAYER` marker (observe mode) the checker starts the opt-in daemon and the read-only report, and exits 0 before
    any control device is opened.
  - Nothing persists across a power-cycle that a stock boot does not leave too: no NAND write and no ROM persistent bit
    of ours (PERSISTENT0 bit 19 is set by stock as well: C2), no fuse, no reboot (C1–C4, R1–R7), and every file the
    add-on writes is in RAM or on the stick (the Addendum 55 player's syncs made the stock UBIFS commit on mtd1 in a
    takeover. Since Addendum 58 the player has none, and since its review neither have the boot scripts: C1, B5).
  - So the recovery from any state the add-on can reach is: **pull the stick and power-cycle.** With the stick left in,
    a wedge repeats deterministically; with it pulled, observe mode runs and the stock app starts.
  - The one exception (Addendum 57): a kill of `cdmp_next` between the updater's FB00(1) (set before kobs-ng verifies the
    file) and its FB00(0) (1.5 s after kobs-ng ends) leaves NAND_SECONDARY_BOOT set. Only a later completed update clears
    it (§2, way 3), and a power-cycle may not. Since the review of Addendum 58 the guard sees that whole window in the
    kernel log, whether kobs-ng runs or not. That covers a file name the box's sh refuses (`(1)`: kobs-ng never runs),
    one kobs-ng cannot open (a space: it exits at once), and the 1.5 s after kobs-ng. It reads the log once and takes its
    last such line, so an earlier update whose asserted line has left the ring and whose deasserted one has not reads as
    what it is, over (the first round's two counts read it as closed during a new update: S18). Still uncovered:
    - a kill decided in the instant before FB00(1)'s printk (the driver stores the bit first, and the kernel is
      preemptible), including a SIGTERM sent just before it whose handler ends the app just after. After such a kill
      nothing checks again: kobs-ng goes on as an orphan and FB00(0) never comes, the next passes find nothing to kill, so
      the guard is not asked again, and the takeover starts our player while kobs-ng is still writing. The kill has
      already decided the outcome (NAND_SECONDARY_BOOT stays set: copy #1 at the next reset), and holding the player back
      would change neither; restarting the stock app there would be worse, since it reloads the USB stack when it finds
      the stick busy (Addendum 58's sixth review, boot-6);
    - the current update's asserted line pushed out of the kernel's 16 KiB log ring by later kernel output (the box's
      dmesg reads the whole ring, and nothing on the box clears it);
    - a dmesg that fails (then `pidof` alone guards).

    That the driver's lines reach dmesg on the unit is read from its code, not yet seen. So the rule stays: no update runs
    while a `MDJ_PLAYER` stick is in the unit, and no such stick carries an update file (BRINGUP §0, F1).
  - The stock app has a second updater (Addendum 58's second review, S16 and T4): a `received_update.gci` that a computer
    sends over the rear USB-B port in MIDI/HID mode, flashed with no confirmation on the unit. The guard sees its FB00
    lines as the first updater's, with the same gaps. So, also: no computer on the rear USB-B port while a `MDJ_PLAYER`
    stick is in (BRINGUP §0). Whether a saved setting can bring MIDI/HID mode up at the stock app's start is not known.
  - The rc.local block's bytes are plain ASCII with `\n` line ends: a CR, `\v`, `\f` or non-ASCII byte is a word
    character to the box's ash and would leave the block unparsed — an inert add-on, a stock unit, but nothing to ship.
  - **Checked by:** `firmware/addon/static_rules_addon.py` (the block is the canonical seven lines, plain bytes;
    13-mutation selftest), `firmware/addon/test_addon.sh` (on the box's ash: parses, returns at once, launches the
    checker once in add-on mode, `stop` launches nothing), `checker_test.sh` scenarios 33–37l (the SIGKILL, the guard
    before every kill with both outcomes, the FB00 window without kobs-ng, the 1.5 s tail, a completed update, an
    earlier update's evicted asserted line, and a fork of the keep-alive listed before it, with every `dmesg` call
    required plain; the whole test runs in a PID namespace of its own, so its `killall` and `pidof` reach only its own
    processes) and, since Addendum 58's sixth review, 39, 40 and 40b (the takeover at the shipped grace and deadline; a
    keep-alive and a fork whose names have blanks) and, since Sander's decision of 2026-11-14, 37m (pid 1 carrying the
    keep-alive's string, listed by the fallback: never signalled, while the keep-alive, cdmp_next and a decoy listed
    after pid 1 each get the takeover's TERM), `brick_audit.py` (the block is in scope), `build_addon_fw.py` (refuses to
    replace any stock file but rc.local), `verify.sh` §3 (`--changed-vs` stock); the update rule: a person, before every
    flash (BRINGUP §0).

### F. Flashing: the human part (BRINGUP §0)
- **F1.** Check the hash against `docs/RELEASES.md`; name the file exactly `cdmpnext_update_6.10.gci`; use a FAT32
  stick; keep stock and custom images on separate sticks; power on for the flash with that stick alone in the unit (no
  `MDJ_PLAYER` or `MDJ_DEBUG` stick: E3).
- **F2.** Use stable power. Hands off during "Updating…", and don't pull the stick. Power off at "Please Power Off".
- **F3.** "Update OK" proves nothing: the flasher ignores kobs-ng's exit status. The proof is the version check, or
  the new image's own evidence (the v2 report).
- **F4.** Keep the stock 6.10 file on the PC. It is the un-brick image for way back 1.

### G. How we work
- **G1. Same gate, same build.** An image goes to the unit only if it passed every gate above in the build that made
  it: a release run of `verify.sh` (no `MDJ_DEV`) with 0 failures, and for an image with the player, a run with
  `MDJ_CLEAR=player` (0 skips).
- **G2. Independent review of boot-path changes.** Any change to the packer, builder, rc.local block, checker or
  wrapper is reviewed by a reviewer who hasn't seen the work. These reviews found the packer bug (Addendum 42) and
  the stale shipped image (A1).
- **G3. Test on the box's own binaries,** not host stand-ins: BusyBox ash, `kobs-ng`, the 2.6.31 unpacker.
  `firmware/extract_rootfs.sh` unpacks them from the stock image for every run. dash accepted what ash rejects
  (Addendum 41).
- **G4. The unit answers first, at no risk.** Whatever the bench can't settle (the real kernel, real hardware) is
  first answered by the unit through instrumentation, before anything depends on it.

## 4. The order of flashes (Addendum 43 §4, revised by Addendum 49)
0. On the PC, Gemini's file must hash to `d0983e3f…ab630`. Work from the docs of this tree only: the BRINGUP in the
   older `mdj_instrument_v2_bundle.zip` predates the restructure and names the wrong next flash.
1. Read "Current version" (BRINGUP §1): the top line of the stock app's update list, which SHIFT+USB shows only while
   the stick in the unit holds, in its root, a file whose name contains `cdmpnext_update` and `.gci`; without one
   nothing appears (Addendum 58 §18). Use a FAT32 stick holding only the stock 6.10 file, its hash checked, and power on
   with it alone in the unit (F1: should the read turn into the flash, the stick is already as F1 wants it); answer the
   indexing question No; read the line, don't scroll the list (a stock bug), don't press EJECT.
   - Older than 6.10: that list's SELECT is the flash of stock 6.10 (F1–F4); then confirm the unit now says 6.10.
   - 6.10: press BACK, never SELECT; skip this step.
   - Newer: press BACK and stop.
2. Flash instrumentation v2 (`e4af1e2f…4aaa`, CLEARED in `docs/RELEASES.md`; the Addendum 58 build, its dry run
   validating the current checker), then capture the `MDJ_DEBUG` report (BRINGUP §3).
3. **Gate** (`tools/mdj_report_check.py`). Every item must say PASS; UNKNOWN and NO DATA count as FAIL:
   - boot bits: HW_RTC_PERSISTENT1 is 0;
   - G1: copy #1 is a valid stream, both copies of the boot structures agree, and every file used is the unit's (the
     copies' extents sane, their "available" sizes equal but in exactly the first MDJ-900's factory layout, in its
     100 MiB mtd0 only: Sander's decisions, 2026-11-07 and 13, Addendum 58 §18; and none of the forms of `kobs_dump.txt`
     the checker refuses as ones a kobs-ng run never prints);
   - G2, recovery not fused off: FAIL when DISABLE_RECOVERY_MODE is blown, UNKNOWN when a reserved fuse bit is
     blown or the reads don't look right (Addendum 48);
   - G3: no unexpected bad blocks in the boot area;
   - G4: MemFree measured;
   - G5: the probe and the dry run are clean.
4. **The add-on image** (`mdj_addon.gci`, `5dd35a73…700d`, CLEARED; E3, Addendum 50, rebuilt in Addendum 58 and for releases A59, Addendum 82, A60, Addendum 87, A61, Addendum 92, and A62, Addendum 94), in three stages, each with
   "pull the stick and power-cycle" as the way back: first with no marker (a stock unit; the report stick may be in),
   then `MDJ_NET` with a token (the LAN shell beside the running stock app), then `MDJ_PLAYER` on a *copy* of the
   rekordbox stick (BRINGUP §5), `MDJ_READONLY` first; since Addendum 57 it waited for the fix release, Addendum 58.
   **F, the serial header, is no longer a precondition** for this step (§2): it remains the backstop for a boot-owning
   player image, which stays NEVER FLASH, and for the hard-brick classes no image of ours touches.
   **G is shelved.** As planned (deliberately boot copy #1, enter USB recovery once), it can strand the unit: nothing
   in 6.10 clears NAND_SECONDARY_BOOT after a boot of copy #1, nobody knows whether the rear rocker resets the
   persistent bits, a stock unit has no shell to set them with, and it wouldn't protect H anyway (Addendum 49 §3).
   It can be reconsidered only with all of these:
   - F in place, and the console attached while G runs;
   - a measurement of whether a rocker-off resets the RTC domain, and for how long it must be off (a read-only
     v2.1 report: HW_RTC_SECONDS across a timed power-off);
   - copy #1 identified: byte-identical to stock 6.10 (then its key slot is the one this chip already boots), or
     audited on the PC (version, partition layout, rc scripts, what its updater does with NAND_SECONDARY_BOOT);
   - both copies of the LDLB and DBBT found and equal (G1), since the ROM's secondary boot reads the second ones;
   - a defined way to set and clear the bits (a dedicated, reviewed mechanism, or F's shell), and a reboot rehearsal;
   - G2 PASS on two reports (no checksum covers `regs.txt`), and its own written, reviewed procedure.
5. A boot-owning player image (`mdj_player.gci`) is not planned any more: the add-on is H. It would need F first and
   its own clearance; `build_player_fw.py` stays `--test-only`.

## 5. Still unknown
These decide the steps after step 3:
- what copy #1 contains, and whether it opens with this chip's key (the stock image carries two key slots: the zero
  key's and an unknown one; the first unit's first report had no copy #1 bytes: Addendum 58 §18);
- the fuse bits (the checker decodes them: its gate item G2, Addendum 48; the first unit: G2 PASS, recovery not fused
  off, Addendum 58 §18);
- where the USB switch sits at reset (GPIO 27; the driver also drives GPIO 11, role unknown);
- MemFree with the stock app idle (the first unit: 18,564 kB after clean cache was dropped, with the stock app running;
  whether it was idle as Addendum 44 §4 meant it, no track streaming, is not recorded: Addendum 58 §18);
- whether the ROM's persistent bits survive switching the rear power rocker off, and for how long it must be off;
- when the ROM clears FORCE_RECOVERY, and what it does when recovery times out;
- whether the MDJ's power button can act as the ROM's recovery switch (PSWITCH);
- whether a power-cycle clears a set NAND_SECONDARY_BOOT bit (Addendum 57: nothing built so far measures it);
- whether modexample.ko's FB00 printk lines ("!!! recovery mode asserted/deasserted") reach dmesg on the unit. This is
  read from the driver's code (an unconditional printk); the add-on checker's update guard takes the last of them. Also
  unknown: how much kernel output a kobs-ng run makes. The stock kernel's log ring is 16 KiB (no `log_buf_len=` on the
  unit's command line), and a ring that wraps between FB00(1) and the guard's read hides the window. BRINGUP §0 stays
  the rule.

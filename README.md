# Deckromancer

**Bringing Gemini MDJ decks back to life.** Deckromancer is a replacement player for the Gemini MDJ-500, MDJ-600,
MDJ-900 and MDJ-1000 DJ media players, built as an opt-in add-on to Gemini's own firmware. It reads rekordbox USB
exports the way Pioneer DJ's players do (beat grids, cues and loops, colour waveforms, My Settings) and syncs with
CDJs and DJM mixers over Pro DJ Link.

> **Not ready for everyday use.** The project is in development and in bring-up on its first unit. Please read the
> status and the safety design below before you go near your own player.

## What it is
- **A new player program for the MDJ's own hardware** (the "cdmpnext" platform: an i.MX23 with an ARM926EJ-S core,
  64 MB RAM, Linux 2.6.31, Gemini's firmware 6.10). It plays MP3, FLAC, WAV and AIFF up to 192 kHz; draws RGB and
  3-band waveforms and phrases from the rekordbox analysis; has four hot cue buttons with an A–D/E–H bank, memory
  cues and loops written back to the stick, quantize, slip, reverse, beat jump, MASTER TEMPO, KEY SHIFT and KEY SYNC
  and a measured scratch model; BEAT SYNC and MASTER over Pro DJ Link; playing from the other MDJ's stick over the
  LINK cable; and, opt-in with a token, a LAN debug shell.
- **Shipped as an add-on, not as a new firmware.** The add-on image is Gemini's own 6.10 update file with the add-on's files
  added to its initial RAM disk and one block appended to its `rc.local` start-up script. Gemini's kernel, boot path,
  stock player and its firmware updater stay exactly as they are.
- **The tooling around it:** the image builders and their independent verifiers, the release gate `verify.sh`
  (the no-brick rules, both images rebuilt byte for byte, every test on a PC, as 32-bit and as ARMv5 under qemu), the
  no-brick rules themselves (`docs/SAFETY.md`) and the research log of how every fact was established
  (`docs/FINDINGS.md`).

## What it is not
- **Not made, endorsed or supported by Gemini, Pioneer DJ or AlphaTheta.** See "Trademarks" below.
- **Not a whole new firmware.** Gemini's kernel, drivers and stock app stay, and so does their size limit: the image
  has very little room left (`docs/DEVELOPING.md`).
- **Not a source of Gemini's firmware.** This repository contains none of it, and no firmware images: every image is
  built from your own copy of Gemini's update file (below).
- **No analysis on the box.** Tracks must be analysed in rekordbox and exported to the stick (the Device Library);
  AlphaTheta's newer OneLibrary is not read.
- **No Pro DJ Link media sharing yet.** CDJs cannot browse the MDJ's stick, and the MDJ cannot load tracks from a CDJ or
  from rekordbox.

## Status (December 2026)
- **In development; nothing here is for everyday use yet.**
- **Bring-up on the first unit, an MDJ-900:** the read-only instrumentation image ran and its report passed the safety
  gate, every item. The add-on's three stages then ran: with no marker the unit behaves as stock; the LAN shell
  answers; the player takes over, reads the library and plays.
- **Release A59 (1 December 2026) ran on that unit** (`docs/FINDINGS.md` Addenda 82-83): the screen the right way up
  and steady, the MDJ-900's buttons mapped (SHIFT included), SoundTouch's keylock. The buttons, the jog, the pitch
  fader, the knobs and the LEDs are measured on the unit (`docs/HARDWARE-ABI.md`).
- **Release A60 (7 December 2026) is the current release** (`docs/RELEASES.md`; Addenda 84-87): the test players since
  A59 built in (the panel's refresh measured again when the unit is still busy at power-on; after a far jump the
  decoder hurries only for what playback needs, so the screen keeps nearly its pace; a second kept ready after each
  hot cue and the CUE point), and the gate made to pass on this public copy itself.
- **Nothing else has run on a real MDJ, CDJ or DJM yet.** BEAT SYNC is checked against Deep Symmetry's packet captures
  of real Pioneer players and against a CDJ stand-in on a PC, not against a real CDJ.
- **One factory layout only.** The safety gate's check of the second firmware copy (G1 in `docs/SAFETY.md` §4) accepts
  exactly the first unit's factory layout so far; another unit's report may stop at the gate, by design.
- Known limits are named in the record (`docs/FINDINGS.md` Addendum 58 and the addenda since, `docs/BRINGUP.md` §5).

## The safety design, in short
- **Never brick the unit, soft or hard**, and never depend on opening it: that is the project's first rule.
  `docs/SAFETY.md` turns it into rules, and every rule names the check that enforces it.
- **Gemini's boot stays in charge.** The add-on's start-up block only starts the add-on's checker in the background; the
  kernel, the stock app and its firmware updater are byte for byte Gemini's.
- **Opt-in per stick.** The player takes over only when a stick with an `MDJ_PLAYER` marker is in the unit at
  power-on. **Pull the stick and power-cycle, and the unit is a stock unit again.** `MDJ_STOCK` on a stick, or holding
  SHIFT + EJECT for 3 seconds while the player runs, hands the unit back to the stock app.
- **Gemini's firmware can always go back on.** The stock app's SHIFT + USB update can flash Gemini's own 6.10 file at
  any time, which removes everything this project added. Every image this project makes keeps that way back.
- **Nothing persistent outside the stick.** Nothing this project runs on the unit writes to the NAND flash, the fuses or the chip's other
  persistent bits, reboots the unit, or writes under `/proc` or `/sys`; `firmware/brick_audit.py` checks this on the
  text of everything that runs on the unit, in every gate run.
- **Only cleared images, only at their step.** An image may go on a unit only when `docs/RELEASES.md` lists its
  sha256 as CLEARED (or STOCK, Gemini's own file), and only at its step in `docs/BRINGUP.md`. Clearing takes a release
  run of the gate with 0 failures and 0 skips and an independent review.

## Supported models
All four run Gemini's single "MDJ Series 6.10" update, `cdmpnext_update_6.10.gci`; the kernel, the driver and the
stock app tell the models apart by a hardware strap at run time, and so does the player.

| model | unit type | status |
|---|---|---|
| MDJ-900 | 0x05 (hub display), 0x0d (LED ring) | the first unit (0x0d): bring-up stages 1–3 have run |
| MDJ-1000 | 0x01, 0x09 | the same platform and image; not run on a unit yet |
| MDJ-600 | 0x11 | the four-pad profile, in the simulator only |
| MDJ-500 | 0x15 | the four-pad profile, in the simulator only |

A unit on an older firmware is brought to 6.10 with Gemini's own file first; on a newer one, stop (`docs/BRINGUP.md`
§1).

## For DJs: installing and removing it
Not yet: see the status. For testers, the procedure is `docs/BRINGUP.md`, step by step, and nothing else; read its §0
(the flash rules) before any flash, Gemini's own included. In short:
1. **Read the unit's "Current version"** (BRINGUP §1): it must be 6.10.
2. **Build the images yourself.** This repository does not distribute firmware images, because they contain Gemini's
   firmware. With your own copy of Gemini's `cdmpnext_update_6.10.gci` (its sha256 is in `docs/RELEASES.md`),
   `release/build_images.sh` builds them (`docs/DEVELOPING.md`), and the build is reproducible: flash an image only if
   its sha256 equals its CLEARED row in `docs/RELEASES.md`.
3. **First the read-only report** (BRINGUP §2–§4): the instrumentation image, flashed with Gemini's own updater
   (SHIFT + USB, the file renamed on the stick to `cdmpnext_update_6.10.gci`), writes a report about your unit to a
   stick, and `tools/mdj_report_check.py` judges it. Only when every item passes does the add-on go on.
4. **Then the add-on** (BRINGUP §5), the same way, in three stages. Markers in the root of a stick decide at every
   power-on:

   | marker | what happens |
   |---|---|
   | none, or `MDJ_STOCK` | a stock unit |
   | `MDJ_NET` (its first line: a token of your choice) | a LAN debug shell beside the stock app: a root shell, so only on a network you trust, and remove it when done |
   | `MDJ_PLAYER` | the player instead of the stock app; use a **copy** of your rekordbox stick (the player writes cues and settings back), with `MDJ_READONLY` at first |
   | `MDJ_READONLY` | nothing is written to that stick |
   | `MDJ_DEBUG`, `MDJ_DIAG` | the read-only report, the first-boot diagnostics (bring-up) |

5. **To remove it:** pull the stick and power-cycle, and the unit is stock. To take the add-on off the unit, flash
   Gemini's own `cdmpnext_update_6.10.gci` the same way, with only the flashing stick in the unit.

Never update the firmware with a `MDJ_PLAYER` or `MDJ_DEBUG` stick in the unit, and keep a computer off the rear USB-B
port while a `MDJ_PLAYER` stick is in (BRINGUP §0 says why).

## For developers
- **The developer guide is `docs/DEVELOPING.md`:** the toolchain and `setup.sh`, the gate `verify.sh`, the release
  process, the safety rules, and the conventions of the record.
- **Quick start** (Ubuntu 24.04, as root): `sudo bash setup.sh` once, then `verify.sh` with Gemini's file and a
  rekordbox export, as "Quick start" below shows; with `MDJ_DEV=1` it is a development run, which clears nothing and
  exits 99 when nothing failed.
- **The tree, file by file:** the tables below, and `player/README.md` (one row for every player source and test).

## What this repository leaves out, and why
- **Gemini's firmware**, and everything taken from it: the stock update file, the images built from it, its unpacked
  file system, and the reports a unit writes (a report carries copies of the firmware). It is Gemini's: download the
  update from Gemini (`release/inputs/private.sha256` has its hash).
- **The owner's music and rekordbox data.** The gate's real-track checks use three commercial tracks with their
  rekordbox analysis and artwork, and his rekordbox export. They are copyrighted music and personal data, so they stay
  private; `release/inputs/*.sha256` lists them by hash (their names replaced by neutral wordings in this copy). With
  your own export a development run works, except for the legs pinned to the owner's export and tracks; a release run
  needs the owner's inputs. The row numbers in that export of the three tracks, and of a few rows beside them in its title
  and playlist lists that the gate also pins (`player/tests/libpin.py`), stay in the gate's checks and the record; the
  highest of them, the row of the title that sorts just before track A's (a `libpin.py` row, not one of the three tracks'),
  shows roughly how many tracks that older test export held.
- **Deep Symmetry's Pro DJ Link captures** (the dysentery project, EPL-1.0): the gate fetches them from their
  repository at a pinned commit (`docs/DEVELOPING.md`).
- **Screenshots rendered from the owner's library** (his titles, playlists and cover art). The record still names
  some of them; the screenshots here are rendered from the synthetic test track.
- **The maintainer's working files**: the handover and the working rules for the coding agents that maintain the
  project, the owner's decisions table, the independent review's prompt, and the maintainer's tools in `maint/` (the
  exporter that makes this copy, which quotes what it removes; the decisions table's generator; the backup; the unit
  and room-search helpers). The record still cites them (as `HANDOVER.md`, `AGENTS.md`, `docs/DECISIONS.md`,
  `release/REVIEW_PROMPT.md`, `maint/`); `docs/DEVELOPING.md` carries their technical content. The gate runs on this
  copy as it is: `release/check_pins.py`, `player/tests/libscan.py` and two shell-parse legs of `verify.sh` tell it by
  what it leaves out and the guide it adds, and the gate VM's lock tools, which the gate runs, are in it
  (`tools/gatevm/`). The record also cites the maintainer's working folders (`work/...`) outside the tree, which are
  not published either.
- **`re/notes/`**: listings made from Gemini's firmware.

## Licence
The project's own code and documents: GNU General Public License, version 2 or (at your option) any later version
(GPL-2.0-or-later; the full text is in `LICENSE`). The vendored code and data keep their own licences:
`THIRD-PARTY.md`.

## Trademarks
Gemini and MDJ are trademarks of their owner; Pioneer DJ, rekordbox, CDJ, DJM and Pro DJ Link of AlphaTheta
Corporation and its affiliates. This project is independent, and not affiliated with or endorsed by any of them.

---

## Layout
| path | what |
|---|---|
| `verify.sh` | the one entry point: the no-brick gates, both images (the cleared one byte for byte), every player test on the host, as 32-bit and as ARMv5, the boot scripts under the box's own BusyBox |
| `setup.sh` | the toolchain on Ubuntu 24.04: zig 0.17.0 (pinned: the image hashes depend on it), qemu-user + binfmt, gcc sanitizers, Python modules, Spleen 2.1.0, psmisc (the boot emulator's host `killall`) |
| `docs/DEVELOPING.md`, `THIRD-PARTY.md`, `.gitignore` | the developer guide (the toolchain, the gate, the release process, the safety rules, the record's conventions), the vendored code and data with their licences, and what version control must never take in |
| `release/` | the release scripts: `build_images.sh` (both images, the player built twice, hashes against the pins), `release_run.sh` (a release run of `verify.sh`), `finish_release.sh` (checks the run, writes the log under a header with the run's own date, zips the project under `mdj/`, assembles the delivery; since release A59, DECISIONS Q68) and `finish_test.sh` (its test on a copy of the tree in a folder named otherwise: 20 bad cases refused, the good run finished, 27 checks, pinned by its leg; one of the gate's own checkers, HANDOVER.md §7), `manifest.sh` (verify.sh's tree hash), `check_pins.py` (every document names the pinned images; since release A60 also in the public copy, which leaves out the maintainer's files: FINDINGS Addendum 87 §3) and `check_pins_test.py` (its test on synthetic trees, the full tree and the public copy: 27 cases, pinned by its leg; one of the gate's own checkers, HANDOVER.md §7); `inputs/*.sha256`, every input the gate uses (`docs/DEVELOPING.md`) |
| `docs/SAFETY.md` | **the no-brick rules**: what counts as a brick, the five ways back, every rule with the check that enforces it, the order of flashes |
| `docs/RELEASES.md` | every firmware file by sha256: STOCK, CLEARED, WITHDRAWN, NEVER FLASH, TEST ONLY |
| `docs/BRINGUP.md` | the procedure on the unit, step by step |
| `docs/HARDWARE-ABI.md` | the control driver and the hardware, as read from the firmware |
| `docs/FINDINGS.md` | the research log: the original findings and Addenda 90 on; how every fact was established |
| `docs/FINDINGS-archive.md` | Addenda 1–57, closed, moved unchanged from `docs/FINDINGS.md` on 2026-11-15 |
| `docs/FINDINGS-archive-2.md` | Addenda 58–89, closed, moved unchanged from `docs/FINDINGS.md` on 2026-12-17 |
| `docs/images/`, `docs/reports/` | screenshots of the player (sim renders of the synthetic test track; those rendered from the owner's library are not in the public copy); the soak reports: 60 minutes, 4 hours, 80 seeds, 480 boots |
| `firmware/` | making and checking `.gci` images (runs on the PC) |
| `player/` | the replacement player and everything that runs on the unit with it: `src/`, `boot/`, `onbox/`, `tests/`, `bench/`, `gen/` (see `player/README.md`) |
| `tools/` | what you run on your PC during bring-up, and two of the gate's own checkers with the gate VM's lock (`gatevm/`) |
| `re/` | the reverse-engineering helpers of the early addenda (not needed to build or verify) |
| `logs/` | the verify runs behind Addenda 45–56 (Addendum 55's release run, #10, as `verify_run10.txt`) and Addendum 58's release run (#16, `verify_addon.txt`; #15, which passed before the finish script's fix, as `verify_run15.txt`), and run #14, the VM's baseline before Addendum 58 (`verify_run14.txt`: the bare `verify.sh` output, without the header the other release logs carry; its tree manifest and times are in FINDINGS Addendum 58 §5) |

### `firmware/`
| file | what |
|---|---|
| `sbv2_pack.py` | the SB v2 container: the ROM's rules (`--check`), same-size repack that refuses an invalid result, `--selftest` |
| `initramfs_rebuild.py` | the kernel LOAD and its initramfs: the one build path (`append_and_pack`), last-member reads, verification against stock, and the one way an image is written (`write_verified`: verified first, then renamed into place); `append_and_pack`'s `zopfli_opts` (since release A59 the add-on's builder passes its own, `build_addon_fw.ZOPFLI_OPTS`; since DECISIONS Q240, FINDINGS Addendum 89, the player test builder the same; the instrumentation builder the module's defaults) |
| `build_instrument_fw.py` | the instrumentation image: stock + `instrument/mdj_logger.sh` + the pre-flight files (refuses a logger that breaks `instrument/static_rules.py`) |
| `build_addon_fw.py` | **the add-on image** (Addendum 50): stock + `addon/mdj_addon.sh` appended to rc.local + the checker, the read-only report, the player and the bring-up tools under new names; refuses a block that breaks `addon/static_rules_addon.py` and any member that would replace a stock file but rc.local; since release A59 (DECISIONS Q90, FINDINGS Addendum 82 §1) it packs the initramfs with zopfli's blocksplittingmax 60 (`ZOPFLI_OPTS`), the same files in a smaller gzip |
| `build_player_fw.py` | a boot-owning player image, **test builds only** (`--test-only`; refuses names the unit's updater would list); not planned any more, the add-on is H; since DECISIONS Q240 (FINDINGS Addendum 89) it packs the initramfs as the add-on's builder does (its `ZOPFLI_OPTS`, blocksplittingmax 60), so the room `verify.sh` §3 prints for this test image is the add-on packing's |
| `gci_members.py` | what an image leaves in the rootfs: compare with sources (`--expect`), with stock (`--changed-vs`), extract (`--extract`) |
| `packing_check.py` | is an image's initramfs packed as the add-on's builder packs it (DECISIONS Q90, Q240; FINDINGS Addendum 89)? It gunzips the image's initramfs, packs that cpio again with the installed zopfli (whose version it does not check: setup.sh installs 0.4.3, and the pins hold the flashed images to its bytes) and the add-on builder's own `ZOPFLI_OPTS`, and wants the image's gzip byte for byte; and (Addendum 89 §10) the file the stock image's length, the stream ending at its gzip trailer, and after it zeros only, exactly to the region's end; each part that fails is marked NOT. `verify.sh` §3 runs it on the player test image (exit 0 and `PACKED AS THE ADD-ON` required) and on v2 (exit 1 and `NOT PACKED AS THE ADD-ON` required); the add-on's own bytes are its pin's |
| `brick_audit.py` | SAFETY C1–C5 and D1 on the text of everything that runs on the unit (the add-on block included; R8 since Addendum 58: no global sync (in C: called, as a function pointer or macro, the syscall in any spelling, a sync command string; none at all in the boot scripts); R3 pins the checker's one `pidof kobs-ng` line and refuses, in the shell scripts, a function or alias named after a stock applet, builtin or binary, eval, trap, source, `.`, and any PATH but the stock one; both as plainly written: FINDINGS Addendum 58 §1.6 says what R3 is shown to refuse, and §7 lists some of the spellings they miss; R9 since Addendum 74: the panel driver's buffer, SAFETY D8 — its path, its descriptor, every mmap, its flip and the pan only on pinned lines of `mdj_fb.h`, its one mapping of the literal 0x3FC00 at offset 0; since test player 5 also FBIO_WAITFORVSYNC, the kernel's wait for the panel's refresh, measured at the start: its number, its wrapper on fb0's descriptor and the one line that calls it, at most 12 waits, and since test player 6e (DECISIONS Q202: measured again while no track plays when refused) the one line of a retry's pass, at most 3 waits; as plainly written, a number built by arithmetic, a path built at run time from pieces that do not name it, a descriptor reached through /proc/self/fd (R7 refuses /proc paths), and a pinned line moved into another function or called more often are not seen — and R1 refuses the stock kernel's mxs_viim; since Fable's second opinion on A59 (FINDINGS Addendum 82 §26) R1's and R9's device numbers are read as the code reads them, makedev's in any C spelling and a mknod's as the box's BusyBox reads it (b, c or u, decimal with any leading zeros), and R9 refuses a node made for the panel driver by number but on the checker's one pinned stock-parity line); `--selftest` plants 209 violations (145 before Addendum 74, 175 before test player 5, 194 before Fable's second opinion on A59, 205 before test player 6e), each to be caught by its rule (R9's pinned lines also edited in place), and requires 6 harmless lines unflagged (a bin path named in prose with no write verb or redirect, a cp source in a bin directory, a plain dmesg piped); `--stockroot` checks the flash-tool list against the stock rootfs |
| `test_firmware.py` | tests of the image tooling (40, the count pinned by `verify.sh` since FINDINGS Addendum 89; 36 before): non-stock input, ROM-valid changes outside the initramfs, members it must not append, a failed build, the stock file as output, each refused; and the packing each builder asks for (since Addendum 89, DECISIONS Q240): the add-on's and the player test image's builders the add-on builder's `ZOPFLI_OPTS`, the instrumentation builder the module's defaults |
| `extract_rootfs.sh` | unpacks an image's root filesystem with the kernel's own code (the tests run the box's BusyBox and kobs-ng from it) |
| `kobs_imgverify.sh` | the unit's own updater (`kobs-ng imgverify`) judging an image, under qemu |
| `imgverify/` | the independent verifier: vendored Rockbox `sbtoelf` (two revisions), a tomcrypt decryptor, the Linux 2.6.31 initramfs unpacker (`imgverify/README.md`) |
| `instrument/` | `mdj_logger.sh` (the logger block appended to rc.local; it copies the boot partition when /proc/mtd gives mtd0 under 128 MiB, the first unit's being 100 MiB, stamps each report "mdj_instrument v2 (FINDINGS Addendum 58)", and since the fourth round, on Sander's decision of 2026-11-12 that the report also reads the CPU clock and the kernel's settings, reads the six CLKCTRL clock registers into `regs.txt`, 19 registers in all, and cpu0's cpufreq rate, governor and available rates, three memory write-back settings and the scheduler settings and timer_list's `.resolution` and `event_handler` lines into `kparams.txt`: FINDINGS Addendum 58 §18; Sander dropped two reads that were more than reads, `cpuinfo_cur_freq` and, at the ninth review's triage, `dirty_writeback_centisecs`, both on 2026-11-13, §19), `static_rules.py` (its 19 allowlisted registers, read once each, through three rules of their own since the ninth review's gate-3: regutil only inside `rr()`, each `rr` call one literal address, the addresses exactly the allowlist; 37 mutations; not pinned (the narrow review's boot-2): the rr form's literal 8-hex address clause, which no plant tests alone (a form rule that takes any word, or lower-case hex, passes the selftest, the allowlist rule then catching the address), and the name's form, a label only (a name rule that takes any word passes it too); and the allowlist compared as a list, not a count (a count-only compare passes the selftest, and a register swapped for another is then caught only by test_logger.sh's argument check, leg 118)), `test_logger.sh` (51 checks in a chroot of the stock rootfs, each run in its own PID and mount namespace; the full report binds one of the machine's own `/proc/sys` files read-only over its fake), `stubs/` |
| `addon/` | `mdj_addon.sh` (the seven-line dispatcher appended to rc.local), `static_rules_addon.py` (pins it to those lines, plain bytes; 13-mutation selftest), `test_addon.sh` (9 checks in a chroot of the stock rootfs under the box's ash) |

### `tools/`
| file | what |
|---|---|
| `mdj_report_check.py` | reads an `MDJ_DEBUG/<n>/` report from the stick and prints the gate of SAFETY §4 item by item (BRINGUP §3), the fuse words decoded (Addendum 48); G1 wants the two copies' "available" sizes equal but in one layout, exactly the first MDJ-900's factory one (copy #0 at 0x300000 and copy #1 at 0x1580000, kobs-ng's places for a 40 MiB boot area) in that unit's 100 MiB mtd0 and no other (Sander's decisions of 2026-11-07 and 13, FINDINGS Addendum 58 §18), which it names on a `layout:` line; G1 also refuses (UNKNOWN) these, which one kobs-ng dump -v never prints (lines as kobs-ng words them, copy numbers in 0-9): a structure copy's Valid line or a firmware copy's line twice, a Valid line for a structure copy but 0 and 1, a structure copy both found and not found, a firmware line for a copy but #0 and #1, a decimal digit other than 0-9 in a copy number (§18's second and third rounds; forms it does not read still pass, as §18 lists, left on record by Sander's decision of 2026-11-13); since the ninth review's fixes it also says UNKNOWN for a dump that lists no firmware copy #0 or #1, as a kobs-ng run cut short leaves it, whose copies' extents it then cannot check (§19); and, as information only (no gate item, never a verdict), the CPU, AHB and EMI clocks derived from the six CLKCTRL registers in `regs.txt` and `kparams.txt`'s settings (cpufreq, memory write-back, scheduler, high-resolution timers; `dirty_writeback_centisecs` no longer among them, an older report's line for it ignored: §19), with one "not in this report" line on a report without them (§18's fourth round) |
| `test_report_check.py` | its test on synthetic reports (copy #1 across a bad block, copy #1 missing, a ROM boot bit set), of the fuse decode, bit by bit, of G1's factory-layout exception (case F; in process, 56 layouts that differ from the factory one in one respect refused, each for that respect, mtd0's size unknown and an mtd0 of 0 B, 39 MiB, one block under 40 MiB, 40, 41, 64 or 127 MiB, or one block either side of 100 MiB among them, and 2 accepted; through the command line the factory places in a 41, 64 or 127 MiB mtd0 UNKNOWN, and in a 40 MiB one PASS, where they are kobs-ng's own layout with equal sizes), and of the `kobs_dump.txt` files one kobs-ng dump -v never prints that G1 refuses (cases G and H: 20 such dumps, each UNKNOWN for its reason, firmware copies #01 and #00 among them; and in case E since the ninth review's fixes three dumps with copy #1 valid that list no firmware line for copy #0, for copy #1 or for either, G1 UNKNOWN, never PASS), and of that information section (case I: the RM's operating states, a bypassed clock, HBUS's fractional mode, 29 edge cases, registers missing or damaged, `kparams.txt` with 18 changes, the timer rule's arms among them, every verdict the same with it and without); case E: 16, case F: 44, case G: 10, case H: 13, case I: 14 of its 123 checks. Since the ninth review's gate-1 it counts its checks and ends `REPORT CHECK TESTS PASSED (123 checks)`, which `verify.sh`'s leg 113 pins, and each list of cases one check runs is pinned by its length; not pinned (the ninth review's fix round's check and the narrow review's gate-5): which cases and which expected lines each check holds (a case replaced by another, or an expected line dropped inside a check, keeps every count) |
| `mdj_link_peer.py` | a laptop on the LINK cable plays the other MDJ for the LINK port's own traffic (Addenda 53, 55): `listen` (every MDJ heard: its Pro DJ Link player number, whether it serves its stick, its track's key; answers its pings), `stat`/`get` (the read-only file service of a player's stick). For the first week, when unit A is still stock (BRINGUP §6a); its codec (beacon version 2) and file client are cross-checked against `mdj_link.h` in `verify.sh` |
| `mdj_prolink_peer.py` | a laptop plays a **CDJ on Pro DJ Link** (Addendum 55): `player --bpm 128 [--master]` claims a player number, sends keep-alives, a status every 200 ms and a beat packet at each of its beats, answers takeover requests and sync control like a CDJ, `--request-at` presses its MASTER, `--ctl-at` plays a mixer; once a second it prints every player and where its beat packets land against its own beats (ms, by kernel receive time), and `--json` logs every beat packet received; `listen` joins and prints what it hears. With no CDJ or DJM at hand, this is what BEAT SYNC is tried against (BRINGUP §6a step 5; §6b is the checklist with real ones); `tests/prolink_interop.py` runs it against the player in a pair of network namespaces, and its codec is cross-checked against `mdj_prolink.h` in `verify.sh` |
| `mdj_net.py` | the PC client of `player/onbox/mdj_netd.c`: shell, logs, files, screenshots, hot-deploy; `--token`/`--token-file` carry the `MDJ_NET` token (Addendum 50: without one the daemon serves only its beacon and log) |
| `mdj_jogrec.py` | reads the jog recorder's file (test player 6a, FINDINGS Addendum 78 §2; `player/src/mdj_jogrec.h`): `: > /tmp/mdj_jogrec` on the unit starts a recording, removing it stops it (since DECISIONS Q211, FINDINGS Addendum 85 §12, also at the first look with a track above 48 kHz loaded, since DECISIONS Q220, FINDINGS Addendum 86 §13, above 44.1 kHz: the recorder pauses, said once in the log, until the track is 44.1 kHz or below or none is loaded) and the player writes `/tmp/mdj_jogrec.bin` (RAM), which `mdj_net.py get` fetches; this prints its header, the reads, how far apart the jog's counts came while it turned, the touch line and the deck's state as it changed (`--state`; since test player 6b, FINDINGS Addendum 79 §1, with the nudge's level), and `--csv OUT` writes every record. Reads the file only |
| `mdj_framerec.py` | reads the per-frame record's file (test player 6f, FINDINGS Addendum 85; `player/src/mdj_framerec.h`; DECISIONS Q200, Q203): `: > /tmp/mdj_framerec` on the unit starts a recording, removing it stops it (since DECISIONS Q211, FINDINGS Addendum 85 §12, also at the first look with a track above 48 kHz loaded, since DECISIONS Q220, FINDINGS Addendum 86 §13, above 44.1 kHz: the recorder pauses, said once in the log, until the track is 44.1 kHz or below or none is loaded) and the player writes `/tmp/mdj_framerec.bin` (RAM), which `mdj_net.py get` fetches; this prints the frames under each urgency rule and, for each far jump, its frames in the first 2 s and 6 s, those over 50, 100 and 200 ms, the longest and what overlapped each slow frame (the decoder, the stick's reads, the renders, the platter); `--seconds` the threads' once-a-second counts, `--csv OUT` every frame. Reads the file only Since test player 6f's check (Addendum 85 §11, its low 3) the frames under each urgency rule come with the window's underruns under it, so a smoother rule's dropouts show beside its frames. Since test player 6f2 (FINDINGS Addendum 86) also the renders the silent stop held silent (under each rule and in a slow frame; the CSV's last column), and `--seconds` the 1 ms reader's and the audio thread's own switches and share of the CPU when the file has them (a file of 6f's has neither; a thread whose counts went back, as a new decoder thread's do, named so, its counts from 0); the urgency letter 'U' among the rules. A recording paused by a track above 44.1 kHz (Q211, Q220) writes its file at the pause, and the next recording's stop writes the same path again: fetch the file after any `stopped` line (6f's second check, its low 1). |
| `shparse_check.py` | every shell script in the project parses with the gate machine's shells (DECISIONS Q68 (1); FINDINGS Addendum 82 §16): a `*.sh` file or one whose first line names sh, bash, dash or ash; bash ones under `bash -n`, the rest, the two rc.local blocks included, under `dash -n`; with `--busybox STOCK_ROOT` the boot path's four scripts also under the stock BusyBox 1.15 ash, under qemu-arm (it refuses `$(( ))`, which dash takes); `--selftest` plants 7 broken scripts (the A58 apostrophe among them), each refused by the shell its rule names, and 3 clean ones; `verify.sh` pins the scripts it finds, 35 (24 under `bash -n`, 11 under `dash -n`; on the public copy, told by `release/check_pins.py`'s marks, 31: 20 and 11, `maint/`'s four bash scripts not in it, since release A60, FINDINGS Addendum 87 §8), so a walk that stopped finding one fails (Fable's second opinion on A59, FINDINGS Addendum 82 §26); not seen, as its docstring lists: a script without `.sh` that names its shell another way (`#!/usr/bin/env -S bash`, `#!/bin/busybox sh`) or names a shell it does not list, a link, a here-document left open, shell code inside a string that runs later. One of the gate's own checkers (HANDOVER.md §7) |
| `vm_quiet_check.py` | on the gate VM, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165; `tools/gatevm/README.md`): `verify.sh` holds the VM's lock (`/var/lib/mdj-vm/lock`) from its first lines to its end, where it is installed, and runs this check right after taking it (exit 75: refused, no leg run) and again as its last leg. It refuses where the lock is installed but this run does not hold it as the gate (a descriptor holding it and `VM_EXCLUSIVE_HELD=gate`; the variable alone exempts nothing, and the check never takes the lock), where it is installed but its file is missing, while an extra lock (`MDJ_VM_EXTRA_LOCK`, for the leg that runs `verify.sh` itself; it only adds a refusal) is held, where one of the four entry scripts of the emulator's clone (`cdj/cdj-nxs2` of a home folder) does not carry the line `tools/gatevm/patch_emulator.sh` puts as its line 2, or another of its lines names `vm-exclusive` (the line is kept here, `ENTRY_LINE`), and while a process of the emulator or its build runs: its program or working folder in `cdj`, `qemu-build*`, `c14gen`, `build/c6x` or `.local/share/CDJ-Emulator` of a home folder (a shell or editor sitting there counts; a command that only names them does not). `--processes emulator\|gate` for `vm-exclusive`; `--entry-line` and `--entry-check DIR` for `patch_emulator.sh`; `--ancestor-holds cdj` for `vm-exclusive --holds cdj` (an entry script started through Python's `subprocess` goes on while the process it descends from holds the lock as cdj); its selftest: 254 cases, counted as they run (253 when not root): the matching of programs and folders, on every program-and-folder pair the emulator's build started on the gate VM (2026-11-26), its two decks and its run-time folders, each in /home/* and in /root, and on folders and programs that are not the emulator's; the gate side's matching; the reading of /proc, on a fake one (a process whose program cannot be read seen by its folder, one whose folder cannot be read by its program, one with neither, this process's own, and an entry that is not a process left out); planted processes in a private footprint that no real check sees (one in each folder of that build, the two decks by their program, the DSP library's, the JIT cache's and the data folders, another user's deck when root, a command that only names them, a gate run, also with an option before its script); the emulator's entry scripts, on private clones (passed with all four carrying the line; refused, naming the script: the line missing, on line 3, with a trailing space or CRLF line ends, the first form left in beside it, plain or with the comment the gate VM's copy had, that commented form alone, another line naming vm-exclusive, no shebang, a script missing, a directory or a fifo (refused unread, at once), a symbolic link (to a device, to a patched script: not followed), one over 1 MiB; root's clone, another home's, the second clone of two, a clone that is a dangling link; also through main()); the lock: held only through a descriptor that holds it and VM_EXCLUSIVE_HELD=gate (refused: the variable alone, the other side's label, a descriptor of another file or of the lock another holds, a descriptor of the lock let go, which the check does not take again, a lock that is a dangling link or cannot be opened; never released), not installed, misconfigured, the extra lock (held, missing, never instead of the real one), MDJ_VM_LOCK ignored, a development run's environment (MDJ_DEV=1, MDJ_CLEAR, MDJ_REAL) still looked at; the ancestor test of vm-exclusive --holds cdj, on a fake /proc (the nearest ancestor holding the lock file's flock exclusive through an open file of its own and started with VM_EXCLUSIVE_HELD=cdj: seen two up, past one that cannot be read, past names that hold ') S 1 ('; not taken for one: without the caller's label cdj or a lock file, a shared flock, a POSIX lock, the lock file open but not held, another file's flock, a holder started as the gate, without the label or with gate first, a gate holder below a cdj one) and live through a Python hop that closes descriptor 9 (a launcher holding the lock: seen; one with it open while another holds it: not); main()'s exit codes in every mode (--ancestor-holds cdj 1 with no ancestor holding), also through the command line (a refusal there for the extra lock, or on the gate VM for its own lock first); verify.sh's own lock block and its reading of the check, on a private lock (taken exclusive for the whole run and recorded, reused from vm-exclusive gate; refused when held, when handed down by the other side, when the check refuses or fails); verify.sh's last leg (once in §10, before its verdict: this check, a FAIL when it refuses) and its leg for the installed copies (a pass when not installed or equal, a FAIL when a copy differs or is missing), each run through verify.sh's own chk; nothing left running. Not pinned: the real paths, /var/lib/mdj-vm and /usr/local/lib/mdj-vm, beyond verify.sh naming the same lock (only the gate VM has them; tools/gatevm/test_gatevm.py, which install.sh and a §0 leg run, holds vm-exclusive.sh and this check to them); the messages' wording, but for the reasons some cases name; the device in the lock's identity (no file of another device with the lock's inode number is planted); the ancestor test's limit of 64 ancestors; vm-exclusive.sh, install.sh and patch_emulator.sh (test_gatevm.py again); as a user, the check seeing other users' processes (no process of another user can be planted). |
| `gatevm/` | the gate VM's one exclusive lock, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165), with `vm_quiet_check.py` above (`gatevm/README.md`): `vm-exclusive.sh` (installed as `/usr/local/bin/vm-exclusive`: `vm-exclusive gate\|cdj COMMAND` runs a command holding the lock, `--holds` tells whether the caller holds it), `install.sh` (sets it up on the gate VM, root-owned, after the tests; `verify.sh` §0 requires the installed copies of `vm-exclusive.sh` and `vm_quiet_check.py` to equal the tree's), `patch_emulator.sh` (makes the emulator's four entry scripts take the lock, with the line kept in `vm_quiet_check.py`; `--check`), `test_gatevm.py` (the three on temporary copies and `verify.sh`'s lock end to end: 76 cases as root, 70 as a user, run by `install.sh` and a `verify.sh` §0 leg). Part of the gate, so in the public copy too: until release A60 they were `maint/gatevm/`, which the public copy leaves out (DECISIONS Q227; FINDINGS Addendum 87 §7). Gate checkers (HANDOVER.md §7) |

## Quick start
```bash
sudo bash setup.sh                       # once
sudo bash verify.sh cdmpnext_update_6.10.gci export.pdb ANLZ0000.EXT ANLZ0000.DAT    # root: the logger test chroots
# optional: MDJ_REAL=dir for the real-track checks (the three tracks' .mp3 .DAT .EXT .2EX, a46/a179 artwork, stick/)
```
The arguments are Gemini's stock 6.10 file and a rekordbox export: the `export.pdb` and one track's `ANLZ0000.EXT` and
`.DAT`. The tests use track A's analysis (the export's row 134), `1791413882611_ANLZ0000.*`. Every step prints PASS, FAIL or skip, and the
exit code is the number of failures (a development run, `MDJ_DEV=1`, never exits 0). The last line says for which
images the `verify.sh` gate holds: the instrumentation image on any release run; the add-on image (it carries the
player) only on a run with `MDJ_CLEAR=player`, which makes the player legs required. `docs/RELEASES.md` lists what else
clearing an image takes (the independent review above all).

To rebuild the images by hand, cross-build the ARM binaries first (see `verify.sh` §2), then:
`python3 firmware/build_instrument_fw.py cdmpnext_update_6.10.gci -o mdj_instrument_v2.gci --probe mdj_probe.armv5`
and
`python3 firmware/build_addon_fw.py cdmpnext_update_6.10.gci -o mdj_addon.gci --player mdj_player.armv5 --netd mdj_netd.armv5 --input-test mdj_input_test.armv5 --output-test mdj_output_test.armv5`.
With zig 0.17.0, this tree gives `e4af1e2f…` and `5dd35a73…`, the cleared images (`docs/RELEASES.md`).

## History
`docs/FINDINGS.md` is the log of how every fact was established, Addendum by Addendum (Addenda 1–57 in
`docs/FINDINGS-archive.md` since 2026-11-15). Addendum 45 covers this
restructure: the old-to-new path map, what was removed and why (all of it is still in the `mdj900-re.zip` it was made
from), the checks added, the four rounds of independent review and what each one changed. Addendum 46 adds the real
tracks, so every leg runs, and says which of the bugs fixed in Addendum 45 could have led to a brick. Addendum 47 is
the full soak. Addendum 48 decodes the fuse words from the reference manual, and fences off a second way to blow a
fuse, through the stock kernel. Addendum 49 is six independent reviews of the whole flow: step G shelved, the serial
header (F) before any boot-owning player image, the gate tightened. Addendum 50 is the add-on image: the player and
the LAN shell opt-in per stick on a stock boot path, three more independent reviews, v2 re-pointed. Addendum 51 is the
MDJ-900 pass: every MDJ has four hot cue buttons (a bank reaches E–H), the audio thread renders one period instead of
90 ms ahead, the buffer is a setting that tunes itself on xruns, rewind-on-jump behind a setting, a latency probe in the
log; only the add-on image's hash moved. Addendum 52 is the scratch pass the sim could prove without a unit: a measured
position-tracking scratch model (3.8 % slow-drag jitter instead of 14 % on a 2048-tick platter, no drift), anti-aliasing
sinc banks above 1.25x, SLIP PAUSE, and an independent review whose six findings (REV, short loops and slip returns under
the hand among them) are fixed and pinned in `deck_test`. Addendum 53 is the pro-feature pass: BEAT SYNC / MASTER between
two players over the LINK port (beacons, an election, the handover, a phase catch and PLAY in phase), playing from the other
player's stick through a read-only file service (byte-identical to a local load in the sim), KEY SHIFT and KEY SYNC on the
existing stretcher, rekordbox's active loops, memory-cue names and the beat countdown — and `tools/mdj_link_peer.py`, so a
laptop can play the other player while unit A is still stock; its independent review found the file service serving the
stick root (where `MDJ_NET` keeps the LAN shell's token), a tempo lurch on the handover, an aligned start off by the
stretcher's look-ahead and a LINK browse that blocked the main loop, and a second review of those fixes found a hand-over
that could hang on a trickling peer, an uncapped RAM copy of the peer's library and a leak on an export with no tracks,
its third look a partial library that got cached, and its fourth an on-air tempo step when master moved to the other
deck — all fixed and pinned in the tests. Addendum 54 measures whether it all fits the unit: exact ARM instruction counts
for every path and format (MP3, FLAC 16/24-bit up to 192 kHz, WAV, AIFF), the RAM with every page locked as the device
locks it, and the real depth of every thread's stack. The CPU fits with room to spare; the RAM fits after three fixes —
the MP3 frame index was allocated for the worst case (24 MB for a 60-minute mix, all of it locked), every thread had an
8 MiB stack (16 MiB of them pinned at start-up), and hi-res tracks with MASTER TEMPO or KEY SHIFT played up to 2× fast —
and source rates stop at 192 kHz. Addendum 55 moves BEAT SYNC and MASTER onto **Pro DJ Link**, the protocol of Pioneer DJ /
AlphaTheta players and mixers, so an MDJ shares one tempo master with CDJs and DJMs: it claims a player number, sends a CDJ's
status and its beat packets at the moment each beat is heard (a small thread; kernel receive times for what arrives), and
hands master over the protocol's way. Its codec rebuilds every packet of Deep Symmetry's CDJ-2000nexus and DJM-2000nexus
captures byte for byte and replays their master handoffs as the real CDJ did, and a CDJ stand-in on a network of two
namespaces (`tools/mdj_prolink_peer.py`) sees the player's beats within ~1 ms of its own. The library's tables now grow to the export
instead of their caps (2.5 MB → 0.4 MB for the real stick), which brings a LINK session's locked RAM from 18.6 to 14.6 MB.
Its independent review found a crash on BROWSE in an empty playlist view, an on-air tempo jump when a master stalls in a
track load, a peer table that dropped the master on a crowded network, beat packets inside loops naming a beat never
reached, a claim that could share a player number, and — the deepest — the DAC placed a period early, which between two
MDJs cancels and against a CDJ would not: the audio thread now publishes where the DAC is (the output clock), the sim plays
behind a buffer, and BRINGUP §6b measures the last unknown against a real CDJ. The first full gate run then found both images
too big for the kernel's initramfs slot — libmad's 32 KB requantization table is now computed at start-up, bit for bit the
shipped one — and the ARMv5 builds' `__sync` helpers, which the new atomics call (and the C library's malloc lock has all
along), were never atomic: the player now links helpers built on the kernel's own compare-and-swap. A second review found the
first beat of an auto loop never sent on the unit, a beat cancelled in the millisecond before it was due, short loops sending
their beat 3/4 of a beat apart, and the real-time audio thread calling malloc (a spin lock in zig's C library) — all fixed,
each with a test that fails without the fix. `logs/` holds the `verify.sh` runs of the tree as uploaded, as restructured
(Addenda 45 and 46), after the soak (47), with the fuse decode (48), after the brick review (49), and as released with
Addendum 58 (`verify_addon.txt`, run #16) and Addendum 55 (`verify_run10.txt`, run #10); `verify_run11.txt` and `verify_run12.txt` (runs #11 and #12) are the release
runs of the handover tree, which failed only Pro DJ Link network sessions, on beat packets the player never sent
(Addendum 56 §5). Addendum 56 is the handover (`HANDOVER.md`, `AGENTS.md`, `release/`) and two decisions: AlphaTheta's
new OneLibrary is not read on the unit (rekordbox still writes the Device Library beside it; unlocking it would cost the
ARM926 at least 17 s a stick), and sharing media with CDJs waits for AlphaTheta's fix of the Pro DJ Link file service it
warned about in August 2026. Addendum 57 took the stock firmware and the export apart again, independently: no path to a
brick but two by hand, each closed by a BRINGUP rule, and three faults of the player (the buttons, the panel after a
takeover, lost playlist entries) that put stage 3 on hold. Addendum 58 is the fix release for them and for the skipped
beat, with nine independent reviews whose findings are fixed, each with a test that fails without the fix, documented
or answered, but three on R3 that Sander deferred to a later addendum; after the seventh, Sander had the sixth round's
change to the beat rule reverted, after the eighth the settings path tells the owner when a write cannot be done, the
first unit's report and the ninth review changed the instrumentation image's logger and probe and the report checker,
and Sander's decisions of 2026-11-14 the boot checker's keep-alive walk and fallback-log line; released with run #16.

# Deckromancer

**Bringing Gemini MDJ decks back to life.** Deckromancer is new player software for the Gemini MDJ-500, MDJ-600,
MDJ-900 and MDJ-1000 DJ media players. It is an add-on: Gemini's own software stays on the unit, and your USB stick
decides which of the two starts. It reads rekordbox USB exports the way Pioneer DJ's players do (beat grids, cues and
loops, colour waveforms, My Settings). So far it plays on the MDJ-900 only. Two of them play in sync over their LINK
ports. With CDJs and DJM mixers that is meant to work too, over Pro DJ Link, but nobody has tried it with real ones yet.

![The player's screen while a track plays: the waveform close up and whole, the time, the tempo and the hot cues](player/tests/screens/playing.png)

> **Not ready for everyday use.** It is still being developed, and so far it runs on two units only, my own MDJ-900s.
> Please read the status and the safety design below before you go near your own MDJ.

## What it is
- **A new player program for the MDJ's own hardware.** It plays MP3, FLAC, WAV and AIFF up to 192 kHz. It shows RGB and
  3-band waveforms, and the phrases that rekordbox has found. It has eight hot cues on four buttons, loops, QUANTIZE,
  SLIP, REV, MASTER TEMPO (KEYLOCK on an MDJ-900), SYNC and MASTER, and you can scratch on the platter. It writes cues and
  loops back to the stick. Over the LINK cable it plays from the other MDJ's stick, its playlists too.
- **What an MDJ-900 has no button for:** beat jump, KEY SHIFT, KEY SYNC, and storing or calling a memory cue (those set in
  rekordbox are shown). The player can do them if you give the job to a spare button, SETTINGS, MIDI or BPM TAP: one line
  in a file on the stick does that ([docs/MANUAL.md](docs/MANUAL.md), chapter 5).
- **How it plays:** the manual for DJs, [docs/MANUAL.md](docs/MANUAL.md), has the buttons, the screen, two units
  together and the settings, with pictures.
- **Shipped as an add-on, not as a new firmware.** The add-on image is Gemini's own 6.10 update file with the add-on's files
  added to its initial RAM disk and one block appended to its `rc.local` start-up script. Gemini's kernel, boot path,
  stock player and its firmware updater stay exactly as they are.
- **The hardware under it:** Gemini's "cdmpnext" platform, an i.MX23 with an ARM926EJ-S core and 64 MB RAM, with the
  Linux 2.6.31 of Gemini's firmware 6.10. For testing there is a LAN debug shell, opt-in by a file with a token on the
  stick.
- **The tooling around it:** the image builders and their independent verifiers, the release gate `verify.sh`
  (the no-brick rules, both images rebuilt byte for byte, every test on a PC, as 32-bit and as ARMv5 under qemu), the
  no-brick rules themselves ([docs/SAFETY.md](docs/SAFETY.md)) and the research log of how every fact was established
  (`docs/record/`, with `docs/FINDINGS.md` as its index).

## What it is not
- **Not made, endorsed or supported by Gemini, Pioneer DJ or AlphaTheta.** See "Trademarks" below.
- **Not a source of Gemini's firmware.** This repository contains none of it, and no firmware images: every image is
  built from your own copy of Gemini's update file (below).
- **No analysis on the box.** Tracks must be analysed in rekordbox and exported to the stick (the Device Library);
  AlphaTheta's newer OneLibrary is not read.
- **No Pro DJ Link media sharing yet.** CDJs cannot browse the MDJ's stick, and the MDJ cannot load tracks from a CDJ or
  from rekordbox.

## Status (January 2027)
- **Two units run it so far, both MDJ-900s, both mine.** The first went the way of the guide
  ([docs/BRINGUP.md](docs/BRINGUP.md)): it wrote a report about itself, the report passed its check on every point, and
  only then came the add-on, first without the player and then with it. The second went straight to the add-on, as the
  guide has it for the second of a pair (§6a, step 7), and plays tracks from the first one's stick over the LINK cable.
  Switching off, taking the stick out and switching on has brought Gemini's software back many times. The buttons, the
  jog wheel, the tempo fader, the knobs and the lights are measured on the first unit (`docs/HARDWARE-ABI.md`).
- **No other model and no CDJ or DJM has been tried yet.** BEAT SYNC with CDJs is checked against Deep Symmetry's packet
  captures of real Pioneer players and against a CDJ stand-in on a PC. Release A64's player also ran beside the software
  of a CDJ-2000NXS2 in an emulator, each following the other.
- **Not tried on a unit yet:**
  - going back to Gemini's software with SHIFT + EJECT
  - going back to Gemini's software with an `MDJ_STOCK` stick
  - LINK between two units with only `MDJ_PLAYER` on their sticks (so far both had the LAN shell's `MDJ_NET` too)
  - Gemini's own file flashed over the add-on (the same updater has put one image of this project over another, on both units)
  - a job for one of the spare buttons: memory cues, beat jump, KEY SHIFT or KEY SYNC
  - putting right the cues that an older release saved
  - the START TIME and STOP TIME knobs, with this release
- **Another unit may be refused, on purpose.** Before the add-on goes on, a program checks the report that the unit
  wrote about itself, and so far it knows the factory layout of the first unit only (G1 in `docs/SAFETY.md` §4).
- **Known limits.** With SYNC on, the tempo fader does nothing while the other player sets the tempo. A track that
  rekordbox has not analysed cannot be in SYNC: it plays at its own fader's tempo, and the screen says so. It can happen
  that two units start with the same network address and do not find each other: switch one of them off and on again.
  The other limits are named in the record (`docs/FINDINGS.md` Addendum 58 and the addenda since, this release's in
  Addendum 110 §6; `docs/BRINGUP.md` §5).

## What is new in release A65
**Release A65 (December 2026) is the current release** (`docs/RELEASES.md`; `docs/FINDINGS.md` Addenda 107 to 111). The
release here before it was A62; A63 and A64 were never published by themselves.

Both of my units have run it since 27 December. I played on both that evening, and with a test build of the player the
day before: the sound never dropped out, and by the players' own logs SYNC kept the beats together to about a thousandth
of a second. (I have not recorded the sound of both together yet.) While I moved the master's tempo fader, the other
deck was up to 15 thousandths behind. rekordbox read the hot cues that a unit had saved.

What is new since A62 for someone who uses a unit:

**As on a CDJ.** I measured SYNC, hot cues, loops, SLIP and REV on the software of a CDJ-2000NXS2 and made this player
do the same, but for a few things ([the manual](docs/MANUAL.md#7-what-differs-from-a-cdj), chapter 7):
- SYNC puts a playing deck on the beat at once. PLAY, hot cues and RELOOP come exactly on the beat, and a nudge stays
  where you put it.
- In SLIP a held hot cue ends by itself after four beats (fewer in a track below 120 BPM), and REV after eight. The
  track is then where it would have been.
- Every loop you make, but for LOOP ROLL, takes the CUE point to its start. In a running loop, press LOOP IN or LOOP
  OUT, and the jog wheel moves that end; to set a new loop, leave the running one first.
- With SLIP on, a white line shows where the track runs on in silence. When a track is over and no other one follows,
  the screen says `END`. PLAY does nothing there. CUE, a hot cue, SEARCH back or the platter turned back take you into
  the track again.
- A master that is twice as fast as your track, or more, is not followed: SYNC blinks red.

**Your cues on a CDJ.** Memory cues, loops and hot cues D to H that you save on this player now show up on a
CDJ-2000NXS2: tried with its own software on a computer, not on a real CDJ yet. With A62 and before they did not, and a
CDJ that saved a cue on such a track could no longer read its beat grid. This release puts such lists right by itself
some seconds after a track is loaded. **Put it on all your units:** an older release stores no new cues in those tracks.

**Also new since A62:**
- On the MDJ-900, the USB and LINK buttons pick whose stick the browser shows: your own, or the other MDJ's with its
  playlists.
- Saving a cue or a setting no longer freezes the screen. If it fails, the screen says so. Nothing shows a save that is
  still going on, so wait ten seconds before you switch off, and half a minute with a mix of an hour (`docs/MANUAL.md`).
- LINK holds when the other unit is not heard for a few seconds. Loading a track no longer freezes the screen.
- A deck in SYNC holds its tempo: before, it wavered by about one percent, mostly because the clock inside the unit runs
  2.3 % slow.
- A deck you have stopped stays stopped when you press TRACK SEARCH while it still slows down.
- Your own settings, such as KEYLOCK and QUANTIZE, stay after a restart (not with `MDJ_READONLY` on the stick).
- Folders of playlists open. The CUE light works as on a CDJ. Every new track starts with hot cues A to D. SHIFT + CUE
  no longer stops the music.
- TRACK SEARCH and the end of a track pass over a track that cannot be played, and say so. Damaged files no longer end
  the player.
- Names with accents stand where you look for them, and Polish, Czech, Turkish, Nordic, Greek, Russian and many other
  letters are drawn.
- A track that rekordbox has not analysed has a bar that shows where you are in it.
- There is a manual for DJs now: [docs/MANUAL.md](docs/MANUAL.md).

## The safety design, in short
These are the rules it is built by. What no unit has done yet stands in the status above.

- **Never brick the unit, soft or hard**, and never depend on opening it: that is the project's first rule.
  [docs/SAFETY.md](docs/SAFETY.md) turns it into rules, and every rule names the check that enforces it.
- **Gemini's boot stays in charge.** The add-on's start-up block only starts the add-on's checker in the background; the
  kernel, the stock app and its firmware updater are byte for byte Gemini's.
- **Opt-in per stick.** The player takes over only when a stick with an `MDJ_PLAYER` marker (an empty folder with exactly
  that name) is in the unit at power-on. **Switch off, take the stick out, switch on, and the unit is a stock unit
  again.** `MDJ_STOCK` on a stick, or holding SHIFT + EJECT for 3 seconds while the player runs, hands the unit back to
  the stock app.
- **Gemini's firmware can always go back on.** The stock app's SHIFT + USB update can flash Gemini's own 6.10 file at
  any time, which removes everything this project added. Every image this project makes keeps that way back.
- **Nothing persistent outside the stick.** Nothing this project runs on the unit writes to the NAND flash, the fuses or
  the chip's other persistent bits, reboots the unit, or writes under `/proc` or `/sys`; `firmware/brick_audit.py`
  checks this on the text of everything that runs on the unit, in every gate run.
- **Only cleared images, only at their step.** An image may go on a unit only when `docs/RELEASES.md` lists its
  sha256 as CLEARED (or STOCK, Gemini's own file), and only at its step in `docs/BRINGUP.md`. Clearing takes a release
  run of the gate with 0 failures and 0 skips and an independent review.

## The four models
All four run Gemini's single "MDJ Series 6.10" update, `cdmpnext_update_6.10.gci`; the kernel, the driver and the
stock app tell the models apart by a hardware strap at run time, and so does the player.

| model | unit type | status |
|---|---|---|
| MDJ-900 | 0x05 (hub display), 0x0d (LED ring) | two units (0x0d) run the player |
| MDJ-1000 | 0x01, 0x09 | the same platform and image; not run on a unit yet |
| MDJ-600 | 0x11 | the four-pad profile, in the simulator only |
| MDJ-500 | 0x15 | the four-pad profile, in the simulator only |

On the other three no track can be loaded yet: PLAY, CUE, BACK and a push on BROWSE do nothing there until somebody has
measured them (`docs/MANUAL.md`, chapter 8).

A unit on an older firmware is brought to 6.10 with Gemini's own file first; on a newer one, stop (`docs/BRINGUP.md`
§1).

## For DJs: installing and removing it
Not yet: see the status. What the player does, button by button, is in the manual,
[docs/MANUAL.md](docs/MANUAL.md). For testers, the procedure is [docs/BRINGUP.md](docs/BRINGUP.md), step by step, and
nothing else; read its §0 (the flash rules) before any flash, Gemini's own included. In short:
1. **Read the unit's "Current version"** (BRINGUP §1): it must be 6.10.
2. **Build the images yourself.** This repository does not distribute firmware images, because they contain Gemini's
   firmware. With your own copy of Gemini's `cdmpnext_update_6.10.gci` (its sha256, the file's fingerprint, is in
   [docs/RELEASES.md](docs/RELEASES.md), which says how to read it), `release/build_images.sh` builds them (BRINGUP §2
   says how), and the build is reproducible: flash an image only if its sha256 equals its CLEARED row there.
3. **First the read-only report** (BRINGUP §2–§4): the instrumentation image, flashed with Gemini's own updater
   (SHIFT + USB, the file renamed on the stick to `cdmpnext_update_6.10.gci`), writes a report about your unit to a
   stick, and `tools/mdj_report_check.py` judges it. Only when every item passes does the add-on go on.
4. **Then the add-on** (BRINGUP §5), the same way, in three stages. Markers in the root of a stick, empty folders with
   exactly these names (only `MDJ_NET` is a text file), decide at every power-on:

   | marker | what happens |
   |---|---|
   | none, or `MDJ_STOCK` | a stock unit |
   | `MDJ_NET` (its first line: a token of your choice) | a LAN debug shell beside the stock app: a root shell, so only on a network you trust, and remove it when done |
   | `MDJ_PLAYER` | the player instead of the stock app; use a **copy** of your rekordbox stick (the player writes cues and settings back), with `MDJ_READONLY` at first |
   | `MDJ_READONLY` | nothing is written to that stick |
   | `MDJ_DEBUG`, `MDJ_DIAG` | the read-only report, the first-boot diagnostics (bring-up) |

5. **To remove it:** switch off, take the stick out, switch on, and the unit is stock. To take the add-on off the unit,
   flash Gemini's own `cdmpnext_update_6.10.gci`, step by step as the end of BRINGUP §0 says: with only the flashing stick
   in the unit, and although the unit says 6.10 already.

Never update the firmware with an `MDJ_PLAYER` or `MDJ_DEBUG` stick in the unit, and keep a computer off the rear USB-B
port while an `MDJ_PLAYER` stick is in (BRINGUP §0 says why).

## For developers
- **To help:** [CONTRIBUTING.md](CONTRIBUTING.md) says what helps most, how a change gets in, and what never does.
- **Every test that needs nothing but this repository,** with one command and without root: `sudo bash setup.sh` once
  (Ubuntu 24.04), then `./check.sh`. It takes more than two hours; `./check.sh --quick`, the part that says most,
  under five minutes.
- **The developer guide is [docs/DEVELOPING.md](docs/DEVELOPING.md):** the toolchain and `setup.sh`, the gate
  `verify.sh`, the release process, the safety rules, and the conventions of the record.
- **The whole test run,** `verify.sh`, is what clears an image. It wants root, Gemini's file, a rekordbox export and one
  track's analysis ("Quick start" below); with `MDJ_DEV=1` it is a development run, which clears nothing and exits 99
  when nothing failed.
- **One check alone:** `./verify.sh --list nudge` names the checks with that word and what each needs, and `./verify.sh
  --only nudge.arm` runs one, with what it needs built first.
- **The tree, file by file:** the tables below, `player/README.md` (one row for every player source and test), and
  `docs/gate-checks.md` (what each check of `verify.sh` proves).

## What this repository leaves out, and why
- **Gemini's firmware**, and everything taken from it: the stock update file, the images built from it, its unpacked
  file system, and the reports a unit writes (a report carries copies of the firmware). It is Gemini's: download the
  update from Gemini (`release/inputs/private.sha256` has its hash).
- **Pioneer DJ's software.** What a CDJ does was measured on the update file of a CDJ-2000NXS2, run on a computer in an
  open-source emulator (`docs/record/A107.md` §1). Neither is here, nor a listing of the program or a picture of a CDJ's
  screen.
- **My music and rekordbox data.** The gate's real-track checks use three commercial tracks with their rekordbox
  analysis and artwork, and my rekordbox export. They are copyrighted music and personal data, so they stay private;
  `release/inputs/*.sha256` lists them by hash (their names replaced by neutral wordings in this copy). With your own
  export a development run works, except for the legs pinned to my export and tracks; a release run needs my inputs. The
  row numbers in that export of the three tracks, and of a few rows beside them in its title and playlist lists that the
  gate also pins (`player/tests/libpin.py`), stay in the gate's checks and the record; the highest of them, the row of
  the title that sorts just before track A's (a `libpin.py` row, not one of the three tracks'), shows roughly how many
  tracks that older test export held.
- **Deep Symmetry's Pro DJ Link captures** (the dysentery project, EPL-1.0): the gate fetches them from their
  repository at a pinned commit (`docs/DEVELOPING.md`).
- **Screenshots rendered from my library** (its titles, playlists and cover art). The record still names some of them;
  the screenshots here are rendered from the synthetic test track, and the pictures of the player's screens that the
  gate compares with (`player/tests/screens/`) from sticks with made-up names.
- **My working files**: the handover and the working rules for coding agents, the page that says where the project
  stands, the table of my decisions, the private part of the record, the independent review's prompt, and my tools in
  `maint/` (the exporter that makes this copy, which quotes what it removes; the decisions table's generator; the
  backup; the unit and room-search helpers). The record still cites them (as `HANDOVER.md`, `AGENTS.md`, `STATUS.md`,
  `docs/DECISIONS.md`, `release/REVIEW_PROMPT.md`, `maint/`); `docs/DEVELOPING.md` carries their technical content. The
  gate runs on this copy as it is: `release/check_pins.py`, `player/tests/libscan.py` and three checks of `verify.sh`
  (`scripts.parse`, `scripts.parse_box`, `docs.current_release`) tell it by what it leaves out and by its
  `THIRD-PARTY.md`, and the gate VM's lock tools, which the gate runs, are in it (`tools/gatevm/`). The record also
  cites my working folders (`work/...`) outside the tree, which are not published either.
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
| `verify.sh` | the one entry point: the no-brick gates, both images (the cleared one byte for byte), every player test on the host, as 32-bit and as ARMv5, the boot scripts under the box's own BusyBox; `--list WORD` names its checks, `--only NAME` runs one |
| `check.sh` | every check of `verify.sh` that needs nothing from outside this repository, with one command and without root; `--quick`: those that say most in under five minutes; `--list`: what is left out, and why; with Gemini's own file, those that need only that as well |
| `setup.sh` | the toolchain on Ubuntu 24.04: zig 0.17.0 (pinned: the image hashes depend on it), qemu-user + binfmt, gcc sanitizers, Python modules, Spleen 2.1.0, clang-format 22.1.8, psmisc (the boot emulator's host `killall`) |
| `docs/DEVELOPING.md`, `THIRD-PARTY.md`, `.gitignore` | the developer guide (the toolchain, the gate, the release process, the safety rules, the record's conventions), the vendored code and data with their licences, and what version control must never take in |
| `release/` | the release scripts: `build_images.sh` (both images, the player built twice, hashes against the pins), `release_run.sh` (a release run of `verify.sh`), `finish_release.sh` (checks the run, writes its log, zips the project, assembles the delivery) with its test `finish_test.sh`, `manifest.sh` (verify.sh's tree hash), `check_pins.py` (every document names the pinned images) with its test `check_pins_test.py`; `inputs/*.sha256`, every input the gate uses (`docs/DEVELOPING.md`) |
| `docs/SAFETY.md` | **the no-brick rules**: what counts as a brick, the five ways back, every rule with the check that enforces it, the order of flashes |
| `docs/gate-checks.md` | what each check of `verify.sh` proves and does not see, by its name; the names behind the line numbers of older texts |
| `docs/RELEASES.md` | every firmware file by sha256: STOCK, CLEARED, WITHDRAWN, NEVER FLASH, TEST ONLY |
| `docs/BRINGUP.md` | the procedure on the unit, step by step |
| `docs/MANUAL.md`, `docs/buttons.md` | the manual for DJs: the buttons, the screen and its messages, two units together, the settings, what to do when something goes wrong; and every button in one table, made from the player's own key table |
| `docs/HARDWARE-ABI.md` | the control driver and the hardware, as read from the firmware |
| `docs/FINDINGS.md`, `docs/record/` | the record: how every fact was established, a file an addendum, with its index; and how the safety rules and the bring-up steps came about |
| `docs/images/`, `docs/reports/` | screenshots of the player (sim renders of the synthetic test track; those rendered from the owner's library are not in the public copy); the soak reports: 60 minutes, 4 hours, 80 seeds, 480 boots |
| `firmware/` | making and checking `.gci` images (runs on the PC) |
| `player/` | the replacement player and everything that runs on the unit with it: `src/`, `boot/`, `onbox/`, `tests/`, `bench/`, `gen/` (see `player/README.md`) |
| `tools/` | what you run on your PC during bring-up, and the gate's own tools: the checks' names and reasons (`gate_*.py`), two checkers, the gate VM's lock (`gatevm/`); and what makes the manual's button table and pictures (`manual/`) |
| `re/` | the reverse-engineering helpers of the early addenda (not needed to build or verify) |
| `logs/` | the verify runs behind Addenda 45 to 58, and, as `verify_addon.txt`, the run that cleared the current release |

### `firmware/`
| file | what |
|---|---|
| `sbv2_pack.py` | the SB v2 container: the ROM's rules (`--check`), same-size repack that refuses an invalid result, `--selftest` |
| `initramfs_rebuild.py` | the kernel LOAD and its initramfs: the one build path (`append_and_pack`), last-member reads, verification against stock, and the one way an image is written (`write_verified`: verified first, then renamed into place) |
| `build_instrument_fw.py` | the instrumentation image: stock + `instrument/mdj_logger.sh` + the pre-flight files (refuses a logger that breaks `instrument/static_rules.py`) |
| `build_addon_fw.py` | **the add-on image** (Addendum 50): stock + `addon/mdj_addon.sh` appended to rc.local + the checker, the read-only report, the player and the bring-up tools under new names; refuses a block that breaks `addon/static_rules_addon.py` and any member that would replace a stock file but rc.local; it packs with zopfli's blocksplittingmax 60 (`ZOPFLI_OPTS`; DECISIONS Q90) |
| `build_player_fw.py` | a boot-owning player image, **test builds only** (`--test-only`; refuses names the unit's updater would list); not planned any more, the add-on is H; it packs as the add-on's builder does (DECISIONS Q240) |
| `gci_members.py` | what an image leaves in the rootfs: compare with sources (`--expect`), with stock (`--changed-vs`), extract (`--extract`) |
| `packing_check.py` | is an image's initramfs packed as the add-on's builder packs it (DECISIONS Q90, Q240; FINDINGS Addendum 89)? The player test image must be, the instrumentation image must not (`verify.sh` §3) |
| `audit_reach.py` | does `brick_audit.py` read all the C that goes into the unit's five programs? It asks the images' compiler which files it takes for each, and names one that the audit does not read; `--selftest` plants seven such mistakes (the checks `brick.reach`, `brick.reach_self`) |
| `brick_audit.py` | SAFETY C1–C5, D1 and D8 on the text of everything that runs on the unit: no NAND, fuse, ROM bit, reboot, screen blank or global sync; what it does not see is in its head. `--selftest` plants 209 violations, each to be caught by its rule; `--stockroot` checks the flash-tool list against the stock rootfs |
| `test_firmware.py` | tests of the image tooling (40): non-stock input, ROM-valid changes outside the initramfs, members it must not append, a failed build, the stock file as output, each refused; and the packing each builder asks for |
| `extract_rootfs.sh` | unpacks an image's root filesystem with the kernel's own code (the tests run the box's BusyBox and kobs-ng from it) |
| `kobs_imgverify.sh` | the unit's own updater (`kobs-ng imgverify`) judging an image, under qemu |
| `imgverify/` | the independent verifier: vendored Rockbox `sbtoelf` (two revisions), a tomcrypt decryptor, the Linux 2.6.31 initramfs unpacker (`imgverify/README.md`) |
| `instrument/` | `mdj_logger.sh` (the logger block appended to rc.local), `static_rules.py` (what it may do, line by line: 19 registers read, nothing written but its report), `test_logger.sh` (51 checks in a chroot of the stock rootfs), `stubs/` |
| `addon/` | `mdj_addon.sh` (the seven-line dispatcher appended to rc.local), `static_rules_addon.py` (pins it to those lines, plain bytes; 13-mutation selftest), `test_addon.sh` (9 checks in a chroot of the stock rootfs under the box's ash) |

### `tools/`
| file | what |
|---|---|
| `mdj_report_check.py` | reads an `MDJ_DEBUG/<n>/` report from the stick and prints the gate of SAFETY §4 item by item (BRINGUP §3), the fuse words decoded (Addendum 48); what makes G1 refuse a report is in its head |
| `test_report_check.py` | its test on synthetic reports: 123 checks |
| `mdj_link_peer.py` | a laptop on the LINK cable plays the other MDJ for the LINK port's own traffic (Addenda 53, 55): `listen` (every MDJ heard: its Pro DJ Link player number, whether it serves its stick, its track's key; answers its pings), `stat`/`get` (the read-only file service of a player's stick). For the first week, when unit A is still stock (BRINGUP §6a); its codec (beacon version 2) and file client are cross-checked against `mdj_link.h` in `verify.sh` |
| `mdj_prolink_peer.py` | a laptop plays a **CDJ on Pro DJ Link** (Addendum 55): `player --bpm 128 [--master]` claims a player number, sends keep-alives, a status every 200 ms and a beat packet at each of its beats, answers takeover requests and sync control like a CDJ, `--request-at` presses its MASTER, `--ctl-at` plays a mixer; once a second it prints every player and where its beat packets land against its own beats (ms, by kernel receive time), and `--json` logs every beat packet received; `listen` joins and prints what it hears. With no CDJ or DJM at hand, this is what BEAT SYNC is tried against (BRINGUP §6a step 5; §6b is the checklist with real ones); `tests/prolink_interop.py` runs it against the player in a pair of network namespaces, and its codec is cross-checked against `mdj_prolink.h` in `verify.sh` |
| `mdj_net.py` | the PC client of `player/onbox/mdj_netd.c`: shell, logs, files, screenshots, hot-deploy; `--token`/`--token-file` carry the `MDJ_NET` token (Addendum 50: without one the daemon serves only its beacon and log) |
| `mdj_jogrec.py` | reads the jog recorder's file (test player 6a, FINDINGS Addendum 78 §2; `player/src/dj/mdj_jogrec.h`): `: > /tmp/mdj_jogrec` on the unit starts a recording, removing it stops it (so does a track above 44.1 kHz: DECISIONS Q211, Q220) and the player writes `/tmp/mdj_jogrec.bin` (RAM), which `mdj_net.py get` fetches; this prints its header, the reads, how far apart the jog's counts came while it turned, the touch line and the deck's state as it changed (`--state`), and `--csv OUT` writes every record. Reads the file only |
| `mdj_framerec.py` | reads the per-frame record's file (test player 6f, FINDINGS Addendum 85; `player/src/dj/mdj_framerec.h`; DECISIONS Q200, Q203): `: > /tmp/mdj_framerec` on the unit starts a recording, removing it stops it (so does a track above 44.1 kHz: DECISIONS Q211, Q220) and the player writes `/tmp/mdj_framerec.bin` (RAM), which `mdj_net.py get` fetches; this prints the frames under each urgency rule and, for each far jump, its frames in the first 2 s and 6 s, those over 50, 100 and 200 ms, the longest and what overlapped each slow frame (the decoder, the stick's reads, the renders, the platter); `--seconds` the threads' once-a-second counts, `--csv OUT` every frame. Reads the file only |
| `shparse_check.py` | every shell script in the project parses with the gate machine's shells (DECISIONS Q68 (1); FINDINGS Addendum 82 §16), the boot path's four also under the stock BusyBox ash. One of the gate's own checkers (HANDOVER.md §7) |
| `gate_checks.py`, `gate_shell.py` | the checks of `verify.sh`: `--list` and `--only` use it (what each check needs), a whole run's end holds what ran against its list, `release/finish_release.sh` looks with it for every check in a run's output, and it holds names, texts and tests in step (the checks `gate.names`, `tests.all_run`, `docs.current_release`, `docs.record`; FINDINGS Addendum 101). `gate_shell.py` reads the script's commands for it, wherever they stand on their lines |
| `format.sh` | lays out the player's C and the C of its tests, one step a line, or says with `--check` what is not laid out so (the checks `source.format`, `format.self`). `.clang-format` says how, `.clang-format-ignore` what is left alone. With clang-format 22.1.8 only, which `setup.sh` fetches |
| `objdiff.py` | two builds of the unit's player compared piece by piece: which functions and which data are not the same bytes, or point at something else; for a clean-up that should change nothing, or one function alone. `python3 -I -B tools/objdiff.py OLD_TREE NEW_TREE` compiles both first. `player/tests/sessions.py` compares what the two do (the check `compare.self` tries both; FINDINGS Addendum 108 §3) |
| `gate_why.py` | why a check failed: the step it ended at with its values, and the lines its programs wrote; `verify.sh` prints it below a FAIL line |
| `gate_private.py` | no name of the owner's library leaves a run's own folder: the filter for what `gate_why.py` prints, and the checks `private.outside`, `private.fixed_names`, `private.self` |
| `test_gate.py` | the gate tried on planted checks (`gate.self`): reasons, `--only`, refusals, checks side by side, checks that neither ran nor were refused, faults in names, texts and places |
| `vm_quiet_check.py` | on the gate VM, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165; `tools/gatevm/README.md`): `verify.sh` runs it first and as its last check. Its selftest has 254 cases |
| `gatevm/` | the gate VM's one exclusive lock, a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165), with `vm_quiet_check.py` above (`gatevm/README.md`). Gate checkers (HANDOVER.md §7) |
| `manual/` | what the manual for DJs does not write by hand. `buttons.py` makes `docs/buttons.md`: it asks the player's own key table (`player/src/common/mdj_keymap.h`) what every button of the MDJ-900 does, with and without SHIFT, and has the words for it. `pictures.py` makes the five pictures in `docs/images/manual/` from the approved screens (`player/tests/screens/`). `--write` makes them again after a change, `--check` says whether they are right (the check `docs.manual`) |
| `oldkernel/` | **the old kernel** (release A64, FINDINGS Addendum 101; `oldkernel/README.md`): 24 of the player's tests on one emulated ARM926 with a Linux kernel of the unit's time (Debian's 2.6.32), whose clock is made to run as slow as the unit's. By hand, in about 14 minutes: it needs `qemu-system-arm` and that kernel. `build.sh`, `initramfs.py`, `init.sh` and `run.sh` build the programs of `tests.txt`, pack them and run them, and `judge.py` says from the log whether each passed; `slowclock.c` makes the clock slow, and `clockreal_test.c` measures the player's true time on it. `verify.sh` builds and packs them and tries the judge (`oldkernel.*`), so that they keep up with the tests, and does not run them |

## Quick start
```bash
sudo bash setup.sh                       # once
./check.sh --quick                       # under five minutes; without --quick more than two hours
```
The whole run, which clears an image, wants root and four files:
```bash
sudo bash verify.sh cdmpnext_update_6.10.gci export.pdb ANLZ0000.EXT ANLZ0000.DAT    # root: the logger test chroots
# optional: MDJ_REAL=dir for the real-track checks (the three tracks' .mp3 .DAT .EXT .2EX, a46/a179 artwork, stick/)
```
The arguments are Gemini's stock 6.10 file and a rekordbox export: the `export.pdb` and one track's `ANLZ0000.EXT` and `.DAT`. The tests use
track A's analysis (the export's row 134), `1791413882611_ANLZ0000.*`. Every check prints PASS, FAIL or skip with its name, a failed one
says why, and the exit code is the number of failures (a development run, `MDJ_DEV=1`, never exits 0). The last line says for which images
the `verify.sh` gate holds: the instrumentation image on any release run; the add-on image (it carries the player) only on a run with
`MDJ_CLEAR=player`, which makes the player legs required. `docs/RELEASES.md` lists what else clearing an image takes (the independent review
above all).

To rebuild the images by hand, cross-build the ARM binaries first (see `verify.sh` §2), then: `python3 firmware/build_instrument_fw.py
cdmpnext_update_6.10.gci -o mdj_instrument_v2.gci --probe mdj_probe.armv5` and `python3 firmware/build_addon_fw.py cdmpnext_update_6.10.gci
-o mdj_addon.gci --player mdj_player.armv5 --netd mdj_netd.armv5 --input-test mdj_input_test.armv5 --output-test mdj_output_test.armv5`.
With zig 0.17.0, this tree gives `e4af1e2f…` and `f96eb97d…`, the cleared images (`docs/RELEASES.md`).

## History
`docs/FINDINGS.md` is the index of the record: a line for each addendum, what it is about and what became of it.

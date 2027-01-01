# What the developers' guide said until release A65

`docs/DEVELOPING.md` was the public copy's alone until release A65, when it became the one guide of both trees. These parts of it say
something else now: a figure or a file that had changed, "this copy" for "the public copy", a list that was not whole. They stand here as
they stood there, word for word.

# Developing the MDJ player

## 2. A machine for the gate
- **Versions behind the release runs:** Ubuntu 24.04.5, gcc 13.3.0, qemu-arm 8.2.2, ffmpeg 6.1.1, Python 3.13 (the
  full gate has run under 3.13; under 3.12 both images came out byte-identical and the selftests passed);
  `release/inputs/pip_freeze.txt` records one such environment. A reviewer also wants clang and llvm-objdump
  (`apt-get install clang llvm`); the gate does not use them: the clang of its own checks is zig's.

## 3. The inputs: private, never committed

**The gate runs on this copy as it is** (release A60): `release/check_pins.py`, `player/tests/libscan.py` and three checks
of `verify.sh` tell it from the maintainer's tree by what it leaves out (`HANDOVER.md`, `docs/DECISIONS.md`, `maint/`) and
this guide. On it, `libscan.py`'s allowances for the lines of the private inputs' manifests and of the gallery's two shot
names, whose names the export replaces, are withdrawn, so a name left there fails the scan; `scripts.parse` counts the
scripts this copy holds (34: `maint/`'s four are not in it), and `docs.current_release` reads the front page and this guide
where they are here. The gate VM's lock tools, which `verify.sh` §0 runs, are in it (`tools/gatevm/`).

## 4. Day to day
- **Conventions:** every fix comes with a test that fails without it, run as `verify.sh` runs it: on the host, under
  ASan+UBSan (TSan when threads are involved), as 32-bit and as ARMv5 under qemu. A new file gets its row in
  `player/README.md`, or in `README.md` for the `firmware/` and `tools/` scripts (`verify.sh` §10 checks both). Each
  change set is an Addendum in `docs/FINDINGS.md` (§9 below). A check of `verify.sh` has a name and its text in
  `docs/gate-checks.md`, whose head has the pattern for a new one; call it by that name, never by a line number.

## 5. The safety rules every change keeps
- **Licences and private data.** Never commit or publish Gemini's firmware or anything taken from it, anyone's music or
  rekordbox data, or Deep Symmetry's captures. A unit's reports (`MDJ_DEBUG/`), its diag folders and screenshots of a
  real library stay outside the tree: a v2 report carries Gemini's firmware (`fw_copy0.sb`, `fw_copy1.sb`,
  `mtd0_boot.bin`). `.gitignore` keeps them out of version control. Keep the vendored licences (`THIRD-PARTY.md`).

## 6. The release process
2. **Write it up:** the FINDINGS addendum (placeholders for the hash and the run number are fine for now) and the
   README rows.
5. **Pin:** the new hash in `verify.sh` (`V3_SHA`, and `V2_SHA` if v2 changed) and its PASS texts, `README.md`,
   `docs/SAFETY.md` §4, the `docs/BRINGUP.md` §5 check and `docs/RELEASES.md` (the new row CLEARED, the old one
   WITHDRAWN with a sentence on why; it counts only once steps 6 and 7 pass, and no commit with the new row is pushed
   before then; revert it if the release is abandoned). `python3 -I -B release/check_pins.py` must print
   `PINS CONSISTENT`. In the maintainer's tree it also reads `HANDOVER.md` and `AGENTS.md`; this copy, which leaves them
   out, it recognises (no `HANDOVER.md`, `docs/DECISIONS.md` or `maint/`, and this guide in `docs/`) and checks without
   them, reading this guide as it reads `AGENTS.md`; any other tree that lacks one of them it refuses
   (`release/check_pins_test.py`).
7. **Finish:** `release/finish_release.sh N WORK_DIR OUT_DIR DELIVER_DIR verify_addon.txt` (the last argument names the
   log: `verify_addon.txt` only for the run that clears a release). It re-checks the run, the PASS line of every check
   by its name, the pins and that the tree is unchanged, writes the run into `logs/` with its header, zips the project
   and puts both images, the zip and `SHA256SUMS` in `DELIVER_DIR`. The zip's top folder takes the name of the folder
   the tree is in: make the run from a tree in a folder named `mdj`.

| change | images it moves | also needs |
|---|---|---|
| `player/src/**` (libmad included), but `atomics.c` and `atomics_mt.c` | the add-on (`V3_SHA`) | a review; the size budget |
| the gate's own checkers: `verify.sh`, every file a "Checked by" line in `docs/SAFETY.md` names, `firmware/extract_rootfs.sh`, `firmware/imgverify/`, `firmware/kobs_imgverify.sh`, `firmware/test_firmware.py`, `tools/mdj_report_check.py` and `test_report_check.py`, `player/tests/probe_tick_test.py` and `probe_tick_shim.c`, `release/release_run.sh`, `finish_release.sh`, `manifest.sh`, `check_pins.py` and its test `check_pins_test.py`, `finish_test.sh`; `tools/shparse_check.py`; `tools/gate_checks.py`, `gate_shell.py`, `gate_why.py`, `gate_private.py` and their test `test_gate.py`; `player/tests/clang_check.py` with `src/mdj_marks.h`, `reach_check.py`, `principles_check.py`; `player/tests/libpin.py`, `libscan.py`, `real_tracks.py`; `tools/vm_quiet_check.py` and the gate VM's lock in `tools/gatevm/` (`vm-exclusive.sh`, `install.sh`, `patch_emulator.sh`, `test_gatevm.py`) | none | an independent review; their selftests and pinned counts still pass; never loosened |

## 9. The record
- **`docs/FINDINGS.md`** is the research log: how every fact was established, Addendum by Addendum (the closed ones
  are in `docs/FINDINGS-archive.md`, 1–57, and `docs/FINDINGS-archive-2.md`, 58–89). Each change set is an Addendum,
  written like the others: what changed, how it was checked, the review and what it changed, the image and the gate.

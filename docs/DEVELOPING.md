# Developing the MDJ player

The developer guide: the machine and the toolchain, the inputs, the day-to-day loop, the safety rules every change
must keep, the release process and its gate, and the conventions of the record. `README.md` has the layout of the tree,
`player/README.md` one row for every player source and test file, `docs/SAFETY.md` the no-brick contract in full.

Where the record cites `HANDOVER.md`, `AGENTS.md`, `docs/DECISIONS.md` or `release/REVIEW_PROMPT.md`, it means the
maintainer's private working files (the handover and the working rules for the coding agents that maintain the project,
the owner's decisions table, the review prompt). They are not in the public copy; this guide carries their technical
content.

## 1. The project in one minute
- **The platform.** Gemini's MDJ-500/600/900/1000 are one platform, "cdmpnext": an i.MX23 (ARM926EJ-S, no FPU; the
  first unit runs at 454.74 MHz), 64 MB RAM, Linux 2.6.31 and Gemini's stock app `cdmp_next`, all from one update file,
  `cdmpnext_update_6.10.gci`.
- **The product.** A replacement player that reads rekordbox USB exports (`export.pdb` and the ANLZ analysis files),
  shipped as the **add-on image** `mdj_addon.gci`: Gemini's 6.10 file with one opt-in hook appended to `rc.local` and
  the add-on's files under names stock does not use. The player runs only when a stick with an `MDJ_PLAYER` marker is in at
  power-on; pull the stick and power-cycle, and the unit is stock again.
- **The second image.** `mdj_instrument_v2.gci`: stock plus a read-only report logger and a pre-flight probe. Its
  report (`tools/mdj_report_check.py`) tells whether a unit has the safety nets the add-on relies on (SAFETY §4).
- **The prime directive.** Never brick the unit, soft or hard, and never depend on opening it.
- **The player's design rules.** The waveforms and the analysis come from the rekordbox export only (no analysis on
  the box), and a track is never buffered whole in RAM.

## 2. A machine for the gate
- **Linux x86-64, Ubuntu 24.04** (`setup.sh` targets it), **as root**: the logger test chroots into the stock rootfs
  and binds one of the machine's own `/proc/sys` files read-only in a mount namespace of its own (so
  `/proc/sys/vm/dirty_expire_centisecs` must have two digits or more); qemu-arm must be registered with binfmt_misc
  with the F flag; the Pro DJ Link legs make network namespaces.
- **A virtual machine works; an unprivileged container does not.** An unprivileged LXC container cannot pass the gate
  (it refuses mknod and caps locked memory); a container works only if it is privileged and has binfmt_misc and
  network namespaces. On macOS or Windows, use a Linux VM.
- **Size.** Two cores and 8 GB are enough; a full release run takes about 70 minutes on two cores. Parallel jobs that
  copy the test stick and the corpus can fill a small disk: copy the corpus at most once, keep outputs small, and watch
  `df -h /`.
- **Toolchain:** `sudo bash setup.sh`, once. It installs zig 0.17.0 and zopfli 0.4.3 (**pinned: every image hash
  depends on both; never upgrade them**), qemu-user and binfmt, the gcc sanitizers, ffmpeg, the Python modules
  (ziglang 0.17.0, zopfli 0.4.3, pycryptodome 3.24.0, pillow 12.3.0, lief 1.0.0, pyrekordbox 0.4.4) and the Spleen 2.1.0
  font. Then check:
  - `grep flags /proc/sys/fs/binfmt_misc/qemu-arm` shows `F` (the registration can vanish when the machine
    restarts; `setup.sh` registers it again; without it the logger leg fails);
  - `sysctl vm.mmap_rnd_bits` reads 28, not 32 (gcc 13's ThreadSanitizer cannot start on kernels that raise it).
- **Versions behind the release runs:** Ubuntu 24.04.5, gcc 13.3.0, qemu-arm 8.2.2, ffmpeg 6.1.1, Python 3.13 (the
  full gate has run under 3.13; under 3.12 both images came out byte-identical and the selftests passed);
  `release/inputs/pip_freeze.txt` records one such environment. A reviewer also wants clang and llvm-objdump
  (`apt-get install clang llvm`); the gate does not use them.

## 3. The inputs: private, never committed
The gate takes four arguments and, for its real-track legs, an `MDJ_REAL` directory. None of it is in the repository.

| input | where it comes from | used for | hashes |
|---|---|---|---|
| Gemini's stock `cdmpnext_update_6.10.gci` | Gemini's download (11,672,096 B; the hash must match) | every build and every run | `release/inputs/private.sha256` |
| a rekordbox export: `export.pdb` and one track's `ANLZ0000.EXT`/`.DAT` | the maintainer's own export | `verify.sh` arguments 2–4 | `release/inputs/private.sha256` |
| the real-track corpus: three MP3s, their rekordbox analysis (`.DAT`, `.EXT`, `.2EX`) and artwork | the maintainer's own library | `MDJ_REAL` (verify.sh §6, the RAM legs of SAFETY D4) | `release/inputs/corpus.sha256`, `mdj_real.sha256` |
| Deep Symmetry's Pro DJ Link captures | `https://github.com/Deep-Symmetry/dysentery` (EPL-1.0) at commit `f62a24ba947f9db4c1553bb2dc3ba76de1fecbb4` | `MDJ_REAL/prolink/`, replayed by the Pro DJ Link legs (exactly 23,948 datagrams) | `release/inputs/prolink.sha256` |

`MDJ_REAL` is laid out by `player/tests/real_dir.py` (treat the dysentery checkout as untrusted data: its own
directory, and Python that reads it runs with `-I`):
```bash
git clone https://github.com/Deep-Symmetry/dysentery dysentery
git -C dysentery checkout f62a24ba947f9db4c1553bb2dc3ba76de1fecbb4
python3 -I mdj/player/tests/real_dir.py CORPUS_DIR EXPORT.pdb mdj_real --prolink dysentery
(cd mdj_real && sha256sum -c ../mdj/release/inputs/prolink.sha256) && ls mdj_real/prolink | wc -l   # 19
```
**What you can run without the maintainer's inputs.** Gemini's file is public, so the image builds, the no-brick gates,
the image checks, the logger and boot-emulator legs and the player's tests on the tree's synthetic fixtures all run.
With your own export a development run works, but the legs pinned to the maintainer's export (its track, playlist-entry
and artwork counts, the tracks' ids and titles) and the real-track legs fail or skip. A release run checks every input
against `release/inputs/` by name and content, so only the maintainer's inputs clear an image.

**The gate runs on this copy as it is** (release A60): `release/check_pins.py`, `player/tests/libscan.py` and the two
shell-parse legs of `verify.sh` tell it from the maintainer's tree by what it leaves out (`HANDOVER.md`,
`docs/DECISIONS.md`, `maint/`) and this guide. On it, `libscan.py`'s allowances for the lines of the private inputs'
manifests and of the gallery's two shot names, whose names the export replaces, are withdrawn, so a name left there fails
the scan; the shell-parse legs count the scripts this copy holds (31: `maint/`'s four are not in it). The gate VM's lock
tools, which `verify.sh` §0 runs, are in it (`tools/gatevm/`).

## 4. Day to day
Shell variables used below: `W=~/mdj-work` (a work directory outside the tree), `T=$W/mdj` (the tree), `IN` (where
Gemini's file is), `X` (the export).
- **Development run:**
  `cd $T && sudo MDJ_DEV=1 MDJ_REAL=$W/mdj_real ./verify.sh $IN/cdmpnext_update_6.10.gci $X/export.pdb $X/ANLZ0000.EXT $X/ANLZ0000.DAT`.
  It allows skips, clears nothing and exits 99 when nothing failed; otherwise the exit code is the number of failures.
- **Faster loops.** Every leg in `verify.sh` has its exact build and run line: copy the one you need. Write every
  output outside the tree: a run fails if the tree changed, and sim output made from real tracks must never reach the
  repository. Examples:
  - the deck tests:
    `cd $T/player && gcc -O2 -std=gnu11 -Wall -Isrc -o /tmp/deck_test tests/deck_test.c -lm && CUE_EXT=$X/ANLZ0000.EXT /tmp/deck_test`
  - the host player and its simulator, on the synthetic fixtures:
    ```bash
    cd $T/player && MAD="$(echo src/mp3/{bit,fixed,frame,huffman,layer12,layer3,stream,synth,timer,version}.c)"
    gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o /tmp/mdj_player src/mdj_player.c $MAD -lpthread -lm
    mkdir -p /tmp/sim && D=$T/player/tests/testdata
    (cd /tmp/sim && /tmp/mdj_player --sim out.raw $D/sim_session.txt --shots /tmp/sim \
        --track $D/synth_caseD_lame.mp3 $D/synth_caseD.DAT $D/synth_caseD.EXT)
    ```
    `--stick DIR` gives it a stick layout, and `--mlock` with `RAM label` reports the locked RAM.
  - the ARM builds: `verify.sh` §2, or `release/build_images.sh`;
  - CPU cost: exact ARM instruction counts under qemu with `player/bench/armcount.sh`, judged at 360 MHz and one
    instruction per cycle (the first unit runs at 454.74 MHz, about 26 % more);
  - Pro DJ Link on a real network: `sudo python3 $T/player/tests/prolink_interop.py PLAYER STICK WORKDIR` (`--arm`: the
    ARMv5 build under qemu; `--tsan`: a ThreadSanitizer build); WORKDIR outside the tree.
- **Warnings.** Expect gcc warnings with `-Wall` on the host builds (misleading indentation from the one-line style, a
  few `-Wstringop-overflow` and `-Wformat-truncation`). The gate does not fail on them; its sanitizer and fuzz legs
  catch real overflows. Change code for a warning only with evidence.
- **Conventions:** every fix comes with a test that fails without it, run as `verify.sh` runs it: on the host, under
  ASan+UBSan (TSan when threads are involved), as 32-bit and as ARMv5 under qemu. A new file gets its row in
  `player/README.md`, or in `README.md` for the `firmware/` and `tools/` scripts (`verify.sh` §10 checks both). Each
  change set is an Addendum in `docs/FINDINGS.md` (§9 below).

## 5. The safety rules every change keeps
`docs/SAFETY.md` is the contract: every rule names the check that enforces it, almost all in `verify.sh`. A rule changes
only when a new fact about the unit requires it, and `docs/FINDINGS.md` records that fact.
- **Only STOCK or CLEARED images go on a unit**, and only at their `docs/BRINGUP.md` step (SAFETY A6). Building an
  image does not clear it. Never hand anyone an image that `docs/RELEASES.md` does not list as STOCK or CLEARED, not
  even "to try".
- **Development players count too.** BRINGUP §5 has two ways to run a player without flashing: `MDJ/mdj_player` on the
  stick, and `tools/mdj_net.py deploy`. Hand one to a tester only when the add-on already runs on that unit (BRINGUP §5,
  stage 3), the binary comes from a tree whose `verify.sh` run had 0 failures (the brick audit and the ARMv5 syscall
  audit included; a development run is enough), and the tester is told it is not cleared and how to drop it (delete
  `MDJ/mdj_player` and power-cycle; a pushed build falls back to the baked player after three early crashes).
- **Every image keeps the way back to Gemini's firmware.** Whatever replaces Gemini's parts keeps a way to flash
  Gemini's stock firmware back; today that is the stock app's SHIFT + USB update.
- **Nothing that runs on the unit writes anything persistent outside the stick:** no NAND, MTD or UBI, no fuses, OTP or
  the ROM's persistent bits, no `/dev/mem`, no regutil or kobs-ng writes, no reboot, no writes under `/proc` or `/sys`
  (SAFETY C1–C5, D1). `firmware/brick_audit.py` enforces it and plants 145 violations to prove it catches them.
- **The boot path changes only with an independent review** (SAFETY G2), and its static rules and selftests must still
  pass. The boot path is `firmware/addon/mdj_addon.sh` (the add-on's rc.local block), `firmware/instrument/mdj_logger.sh`
  (v2's), `player/boot/mdj_checker.sh` and `checker_wrapper.sh`, the builders, `firmware/sbv2_pack.py` and
  `firmware/initramfs_rebuild.py`. The same goes for the gate's own checkers (§7). A boot-owning player image stays
  NEVER FLASH.
- **Never weaken the gate:** no new skip, no dropped leg, no loosened grep or tolerance; the selftests' plant counts are
  pinned. A run must leave the tree as it found it (checked). A development run (`MDJ_DEV=1`) never clears anything.
- **The cleared images bake files; edit them only to re-clear.** The v2 image bakes `player/onbox/mdj_probe.c` (with
  `player/src/atomics_mt.c`), `firmware/instrument/mdj_logger.sh` (its rc.local block), `player/boot/mdj_checker.sh` and
  `checker_wrapper.sh`. The add-on bakes `firmware/addon/mdj_addon.sh`, the checker, the logger (as `mdj_report`), the
  player (which links `atomics_mt.c`), and `mdj_netd`, `mdj_input_test` and `mdj_output_test` (which link
  `player/src/atomics.c`). An edit to `atomics_mt.c` moves both images, one to `atomics.c` the add-on only.
- **The image has a hard cap.** The initramfs gzip may be at most 7,342,846 B (the stock slot, which cannot grow
  without moving the kernel behind it); the add-on has **1,178 B** of room left. Measure before adding anything the
  add-on bakes, and measure **by building**, never by adding up source bytes: compression is not additive (a change that
  added 936 B to the player made the room larger; taking 39 B out of the logger cost 551 B). The builders fail closed,
  so an overrun is a failed build, not a bad image; but no leg pins the room.
- **The player's real-time audio thread never allocates and never takes a lock that can spin** (SAFETY D5). Every page
  of the player is locked into RAM (`mlockall`), so the RAM budget is SAFETY D4.
- **Never blank the display:** FBIOBLANK with a nonzero value or TIOCL_BLANKSCREEN oopses the stock kernel's panel
  driver, and the LCD stays dark until a power-cycle (SAFETY D1).
- **The `/dev/keyb` key words are resistor-ladder codes, not bitmasks** (`docs/HARDWARE-ABI.md`).
- **Pro DJ Link** uses UDP 50000–50002 only and sends only what a CDJ sends; what arrives can change only the sync
  state (D7). The LINK file service serves only `Contents/` and `PIONEER/`, read-only (D6). Settings and cue write-back
  go to the stick only, never with `sync()` (D3): each file replaces the old one in an order a pull cannot break.
- **Licences and private data.** Never commit or publish Gemini's firmware or anything taken from it, anyone's music or
  rekordbox data, or Deep Symmetry's captures. A unit's reports (`MDJ_DEBUG/`), its diag folders and screenshots of a
  real library stay outside the tree: a v2 report carries Gemini's firmware (`fw_copy0.sb`, `fw_copy1.sb`,
  `mtd0_boot.bin`). `.gitignore` keeps them out of version control. Keep the vendored licences (`THIRD-PARTY.md`).
- **Untrusted data:** anything downloaded or extracted goes into a directory of its own, and Python that reads it runs
  with `-I`.

## 6. The release process
A change reaches a unit in this order; `release/` turns the mechanical steps into commands. A release is done when
all eight steps are.
1. **Change and test.** Each fix gets a failing-first test; `verify.sh` gets a leg when a SAFETY rule depends on the fix.
2. **Write it up:** the FINDINGS addendum (placeholders for the hash and the run number are fine for now) and the
   README rows.
3. **Independent review** (G2). A reviewer who has not seen the work (a person, or a fresh agent with no history) gets
   a read-only snapshot of the tree, the previous release's tree and the draft addendum, and returns findings, most
   severe first (blocker, high, medium, low, note), each with the place, a concrete failure scenario and the evidence.
   In order of importance: anything that could brick the unit or write anything persistent outside the stick (which
   image members change, against the build scripts and `verify.sh`); the changed code (threads, shared state,
   overflow, error paths); whether each new test would fail on the old code; the gate's new or changed legs (a leg that
   can pass vacuously, a FAIL a grep for success words could match, an exit code ignored, a failure turned into a skip);
   and the draft's claims (sizes, counts, margins, timings). The reviewer works in its own directory, never changes the
   trees, may run single tests (not `verify.sh` whole) and never beside a release run. Every finding is fixed, with a
   test that fails without the fix, or answered, in the addendum.
   - Mandatory for any boot-path change and any change to a gate checker. One full review per material change; if it
     finds nothing above low, its lows are fixed and recorded without another round (a fix to a test or a checker gets
     one check by a fresh reviewer, and the release run re-checks everything); anything medium or worse is reviewed
     again.
   - A boot-path change also gets a second-opinion review by a different reviewer (another model or person) and a
     one-page, plain-language go/no-go note for the owner: what changes, what could go wrong on the unit, what protects
     it.
   - When a round changes a gate checker, a coverage claim is swept against every mutation list the reviews have
     produced, not only the round's own; the claim, its counts and what stays unpinned are written identically in the
     checker's docstring, the `verify.sh` leg text and the `player/README.md` row.
4. **Build:** `release/build_images.sh STOCK.gci OUT_DIR [PREVIOUS_ADDON.gci]`. It checks the cross-build is
   deterministic and prints each image's sha256 against the pins in `verify.sh`; with the previous add-on given, it
   lists the members that differ (a player-only release shows exactly `usr/bin/mdj_player` and `etc/mdj_build.txt`).
   Exit 0: both images match their pins; exit 3: an image differs (expected for a new release until step 5).
5. **Pin:** the new hash in `verify.sh` (`V3_SHA`, and `V2_SHA` if v2 changed) and its PASS texts, `README.md`,
   `docs/SAFETY.md` §4, the `docs/BRINGUP.md` §5 check and `docs/RELEASES.md` (the new row CLEARED, the old one
   WITHDRAWN with a sentence on why; it counts only once steps 6 and 7 pass, and no commit with the new row is pushed
   before then; revert it if the release is abandoned). `python3 -I -B release/check_pins.py` must print
   `PINS CONSISTENT`. In the maintainer's tree it also reads `HANDOVER.md` and `AGENTS.md`; this copy, which leaves them
   out, it recognises (no `HANDOVER.md`, `docs/DECISIONS.md` or `maint/`, and this guide in `docs/`) and checks without
   them, reading this guide as it reads `AGENTS.md`; any other tree that lacks one of them it refuses
   (`release/check_pins_test.py`).
6. **Release run:** `sudo release/release_run.sh N WORK_DIR STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT MDJ_REAL_DIR`. It
   checks every input against `release/inputs/` first, and must end `== done: 0 failure(s), 0 skip(s)` with every leg
   required (`MDJ_CLEAR=player`, `MDJ_REAL` with `prolink/`). Runs are numbered (#16 was the last); after a failure, fix,
   rebuild, re-pin if a hash moved and run again with the next number. Don't touch the tree while it runs, and give it
   the machine to itself: the Pro DJ Link legs are timed (no builds, no interop or other network-namespace tools beside
   it, no git command that rewrites the work tree).
7. **Finish:** `release/finish_release.sh N WORK_DIR OUT_DIR DELIVER_DIR verify_addon.txt` (the last argument names the
   log: `verify_addon.txt` only for the run that clears a release). It re-checks the run, the pins and that the tree is
   unchanged, writes the run into `logs/` with its header, zips the project and puts both images, the zip and
   `SHA256SUMS` in `DELIVER_DIR`. The zip's top folder takes the name of the folder the tree is in: make the run from a
   tree in a folder named `mdj`.
8. **Deliver and report:** the images and the zip with their hashes, the gate result and the next step on the unit.

What each kind of change costs:

| change | images it moves | also needs |
|---|---|---|
| `player/src/**` (libmad included), but `atomics.c` and `atomics_mt.c` | the add-on (`V3_SHA`) | a review; the size budget |
| `player/onbox/mdj_netd.c`, `mdj_input_test.c`, `mdj_output_test.c` | the add-on | a review; the size budget |
| `player/onbox/mdj_probe.c` | v2 (`V2_SHA`) | v2 cleared again; a review |
| `player/src/atomics_mt.c` | v2 (the probe) and the add-on (the player) | both cleared again; a review; the size budget |
| `player/src/atomics.c` | the add-on (the three on-box tools) | a review; the size budget |
| `firmware/instrument/mdj_logger.sh` | v2 (its rc.local block) and the add-on (`mdj_report`) | boot path: a mandatory review; `static_rules.py` and its 37 mutations, `test_logger.sh` |
| `player/boot/mdj_checker.sh`, `checker_wrapper.sh` | both images for the checker; v2 alone for the wrapper | boot path: a mandatory review; the boot emulator (`checker_test.sh`, 97 checks in each shell) and the boot soak, on a machine that can mknod; a new v2 on-box dry run |
| `firmware/addon/mdj_addon.sh`, the builders, `sbv2_pack.py`, `initramfs_rebuild.py` | whatever they build | boot path: a mandatory review; the static rules and selftests |
| `verify.sh`'s build lines (`ARM`, `PLAYER_ARM`, `MAD`) and their copy in `release/build_images.sh` | both images (a flag changes the bytes) | the two files kept identical; a review; both cleared again |
| the gate's own checkers: `verify.sh`, every file a "Checked by" line in `docs/SAFETY.md` names, `firmware/extract_rootfs.sh`, `firmware/imgverify/`, `firmware/kobs_imgverify.sh`, `firmware/test_firmware.py`, `tools/mdj_report_check.py` and `test_report_check.py`, `player/tests/probe_tick_test.py` and `probe_tick_shim.c`, `release/release_run.sh`, `finish_release.sh`, `manifest.sh`, `check_pins.py` and its test `check_pins_test.py`, `finish_test.sh`; `tools/shparse_check.py`; `player/tests/libpin.py`, `libscan.py`, `real_tracks.py`; `tools/vm_quiet_check.py` and the gate VM's lock in `tools/gatevm/` (`vm-exclusive.sh`, `install.sh`, `patch_emulator.sh`, `test_gatevm.py`) | none | an independent review; their selftests and pinned counts still pass; never loosened |
| documents, tests, the other `tools/` and `release/` files | none | the gate still runs (the documentation leg; the tree unchanged by the run) |

## 7. What `verify.sh` runs
| § | what |
|---|---|
| 0 | before anything, the gate VM's exclusive lock, where it is installed, and `tools/vm_quiet_check.py` (never the CDJ emulator beside a gate run: exit 75, no leg run, while it or its build runs; a machine without the lock or the emulator passes); the inputs and the toolchain: the stock file's hash, the lock's check and tools tested on temporary copies (`vm_quiet_check.py --selftest`; `tools/gatevm/test_gatevm.py`, 76 cases as root), the installed copies equal to the tree's where they are installed, zig 0.17.0, the stock rootfs unpacked with the kernel's own code, qemu |
| 1 | the no-brick gates: the brick audit with its 209 plants and 6 harmless lines, the flash-tool list against the stock rootfs, the static rules of the logger (37 mutations) and of the add-on block, with their mutation selftests |
| 2 | the ARMv5 cross-builds (deterministic) |
| 3 | both images built and byte-identical to their pins, the player test image, the builders refusing what they must, member checks against stock, the boot ROM's rules, the independent verifier (Rockbox sbtoelf, the 2.6.31 unpacker), the unit's own updater under qemu, the report checker |
| 4 | the instrumentation logger as the box runs it, in a chroot of the stock rootfs |
| 5 | the player on the host: deck, scratch, sync, LINK, Pro DJ Link, the output clock and the other tests, the sim sessions, sanitizers, the no-allocator rule, the audio, display and button tests, the device path's start in order, the probe under a model of the unit's scheduler |
| 6 | the real rekordbox export (`MDJ_REAL`): real tracks, artwork, the stick layout, the RAM budget (D4), the Pro DJ Link captures, the network interop, the skipped-beat sessions, cue write-back on a stick copy, the keymap file, the stick write paths |
| 7 | the player as 32-bit (ILP32, like the target) |
| 8 | the ARMv5 binaries under qemu-arm: the tests, the atomics as the unit runs them, the player on a real network, the syscall audit, the image's input tool and probe |
| 9 | the CPU budget on the ARM926: exact instruction counts |
| 10 | the documents (every file listed) and the tree left unchanged by the run |

The last line says for which images the gate holds: the instrumentation image on any release run; the add-on image (it
carries the player) only on a run with `MDJ_CLEAR=player`, which makes the player legs required.

## 8. Lessons that cost time
- zig cc treats `-c` with `-Wl,--gc-sections` as a relocatable link that keeps nothing: that is why there is a
  `PLAYER_ARM_C` line for `-c` compiles. `-Oz` is the same as `-Os`.
- zig 0.17's malloc spins on `__sync` byte locks. On ARMv5 those are libcalls into the project's helpers, and the arguments arrive
  without being extended: use `uint32_t` parameters with explicit masks, and return zero-extended values. The real-time
  thread must not allocate.
- The image cap is real: a first gate run once found both images over it.
- The qemu binfmt registration can disappear between sessions (§2).
- `memcmp` on a padded struct fails at `-O2`: compare the fields.
- `pkill -f <pattern>` can match your own shell command and kill it.
- `python3 -I` ignores `PYTHONDONTWRITEBYTECODE`: use `-B` (as `release/` does) or set `sys.dont_write_bytecode`.
  Otherwise an import writes `__pycache__` into the tree, and a release run then fails its last leg.
- Start a release run only on the final tree, on an otherwise idle machine: the Pro DJ Link legs are timed, and under
  qemu they have little slack (an ARMv5 leg once failed with other builds beside it, and passed alone).
- `verify.sh`'s tree check leaves out `./.git`, so the tree can be a git repository; still run no git command that
  rewrites the work tree (checkout, switch, stash, reset, merge, rebase) while a release run is going.
- File modes count in the tree hash, and git keeps only the executable bit: keep files at 644 or 755.
- `boot_harness.sh` copies the host's applets into its stub directory: a stub written there with `> "$B/x"` must never
  land on a link to the host's binary (it once replaced a container's `/usr/bin/mknod`). Copy, never `ln`; and treat a
  container's boot-emulator result as iteration, the gate machine's as the evidence.

## 9. The record
- **`docs/FINDINGS.md`** is the research log: how every fact was established, Addendum by Addendum (Addenda 1–57,
  closed, in `docs/FINDINGS-archive.md`). Each change set is an Addendum, written like the others: what changed, how it
  was checked, the review and what it changed, the image and the gate.
- **Decisions are recorded as they were made**, and the record credits the owner only with what he decided.
- **`README.md`** keeps the layout and the script tables (`verify.sh` §10 checks the scripts are listed);
  **`player/README.md`** keeps one row per file (checked too).
- **The pins stay consistent** (`release/check_pins.py`): every document that names an image names its pinned hash,
  and a withdrawn hash appears only on a line that says so.
- **`docs/RELEASES.md`** lists every firmware file ever built, by sha256 and status: STOCK, CLEARED, WITHDRAWN, NEVER
  FLASH, TEST ONLY.

## 10. Open work
In order: the next add-on release (the player's screen turned and steady, the MDJ-900's button layout with its SHIFT
functions, three known player limits and the release tooling's fixes, and room in the image won back first); the rest
of the first unit's bring-up (the jog, the BROWSE knob's direction, the pitch fader, the LED walk); BEAT SYNC with a
real CDJ (BRINGUP §6b: the DAC offset is the one figure no test here can know); the Pro DJ Link media layer, once
AlphaTheta's security fixes are out; the LINK file service (unauthenticated and bound to every interface: bind it to the
LINK port, give it a token, or make sharing opt-in); the gate printing a failed network leg's details; later, two
add-ons (an everyday one without the development tools, and a development one); and, long term, a firmware of the
project's own, which first needs a recovery path proven on a unit without opening it.

## 11. Words used in this project
- **stock**: Gemini's firmware 6.10 and its app `cdmp_next`.
- **the checker** (`mdj_checker.sh`) and **the wrapper**: the boot-time logic that decides between stock and the player.
- **the hatch**: a way back to stock that needs no screen: an `MDJ_STOCK` file on a stick, or SHIFT+EJECT held 3 s.
- **the markers**, files or folders on a stick: `MDJ_PLAYER` opts into the player; `MDJ_NET` into the LAN shell (its
  first line is the token); `MDJ_STOCK` hands the unit back to stock; `MDJ_DEBUG` takes the v2 report; `MDJ_DIAG` the
  first-boot diagnostics; `MDJ_READONLY*` (any case or extension) stops cue write-back and settings writes.
- **the stick files**: `MDJ/mdj_settings.txt` holds the settings, `MDJ_KEYMAP.txt` the button map.
- **the gate**: either `verify.sh`'s release run (G1 in SAFETY §3) or the v2 report's items G1–G5 (SAFETY §4).
- **A–G**: the rule families in SAFETY §3. **F**: the serial console (not used). **G**: the shelved recovery rehearsal.
  **H**: the opt-in player, realized as the add-on.
- **LINK**: the MDJ-900's network port, used for MDJ-to-MDJ beacons and file sharing.
- **Pro DJ Link**: Pioneer DJ's and AlphaTheta's network protocol. The sync layer is done; the media layer (dbserver
  and NFS) is not.
- **ANLZ** (`.DAT`, `.EXT`, `.2EX`): rekordbox analysis files. **pdb**: `export.pdb`, the Device Library.
- **the sim**: `mdj_player --sim`, the player on a PC driven by a script.

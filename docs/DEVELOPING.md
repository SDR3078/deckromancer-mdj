# Developing the MDJ player

The developer guide: the machine and the toolchain, the inputs, the day-to-day loop, the safety rules every change must keep, the release
process and its gate, and the conventions of the record. `README.md` has the layout of the tree, `player/README.md` a line for every player
source and test file, `docs/SAFETY.md` the no-brick contract in full, and [MANUAL.md](MANUAL.md) what the player does for a DJ. In the public
copy `CONTRIBUTING.md` says how a change gets in.

Where the record or this guide cites `HANDOVER.md`, `AGENTS.md`, `STATUS.md`, `docs/DECISIONS.md` or `release/REVIEW_PROMPT.md`, it means
the maintainer's private working files (the handover and the working rules for the coding agents that maintain the project, the page that
says where it stands, the owner's decisions table, the review prompt). They are not in the public copy; this guide carries their technical
content. It is the one guide of both trees, and what is said here of "the public copy" holds where those files are missing.

## 1. The project in one minute
- **The platform.** Gemini's MDJ-500/600/900/1000 are one platform, "cdmpnext": an i.MX23 (ARM926EJ-S, no FPU; the first unit runs at 454.74
  MHz), 64 MB RAM, Linux 2.6.31 and Gemini's stock app `cdmp_next`, all from one update file, `cdmpnext_update_6.10.gci`.
- **The product.** A replacement player that reads rekordbox USB exports (`export.pdb` and the ANLZ analysis files), shipped as the **add-on
  image** `mdj_addon.gci`: Gemini's 6.10 file with one opt-in hook appended to `rc.local` and the add-on's files under names stock does not
  use. The player runs only when a stick with an `MDJ_PLAYER` marker is in at power-on; pull the stick and power-cycle, and the unit is
  stock again.
- **The second image.** `mdj_instrument_v2.gci`: stock plus a read-only report logger and a pre-flight probe. Its report
  (`tools/mdj_report_check.py`) tells whether a unit has the safety nets the add-on relies on (SAFETY §4).
- **The prime directive.** Never brick the unit, soft or hard, and never depend on opening it.
- **The player's design rules.** The waveforms and the analysis come from the rekordbox export only (no analysis on the box), and a track is
  never buffered whole in RAM.

### Where to look first
`README.md` says which folder holds what. In the player:

| path | what |
|---|---|
| `player/src/mdj_player.c` | the app: its state (`app_t`, in named parts, each with its owner), the decoder thread, `main` and the main loop, the contract with the checker (exit 42 = hand back to stock, 43 = can't drive this hardware). The rest of it is in parts that it alone includes |
| `player/src/dj/app_load.h`, `app_sync.h`, `app_audio.h`, `app_screen.h` | the app's parts: the stick's writes and a track's load; the deck's actions, BEAT SYNC and Pro DJ Link, `act_key`; the audio thread; the screens, the diagnostics, the jog display and the LEDs |
| `player/src/dj/app_link.h`, `app_input.h`, `app_stick.h`, `app_sim.h` | ... the other player's stick and the browser; the 1 ms reader and the main loop's pass over the keys; the stick; the sim (`--sim OUT.raw SCRIPT`) |
| `player/src/dj/mdj_deck.h`, `mdj_engine.h`, `mdj_pcm.h`, `mdj_src.h` | the deck, the playback clock and resampler, the decoded-PCM window, the audio sources |
| `player/src/common/mdj_audio.h`, `mdj_outclock.h` | ALSA through raw ioctls, and where the DAC is (the output clock behind beat timing) |
| `player/src/dj/mdj_prolink.h`, `mdj_plnet.h`, `mdj_sync.h` | the Pro DJ Link codec, its sockets and beat thread, and SYNC/MASTER logic |
| `player/src/dj/mdj_link.h`, `player/src/common/mdj_net.h`, `mdj_fopen.h` | the LINK port: beacons, and the read-only file service between MDJs; the network port itself, with its address |
| `player/src/dj/mdj_library.h`, `mdj_anlz.h`, `mdj_cues.h`, `mdj_wave.h`, `mdj_anlz_write.h` | the rekordbox export: pdb, ANLZ, cues, waveforms, cue write-back |
| `player/src/atomics_mt.c`, `atomics.c` | ARMv5 `__sync` helpers: atomic ones for the player and, since Sander's decision of 2026-11-13, the probe (kernel `__kuser_cmpxchg`); non-atomic ones only for the single-purpose on-box tools |
| `player/boot/` | the checker and its wrapper (what decides, at boot, between stock and our player) |
| `player/onbox/` | `mdj_probe` (v2's pre-flight), `mdj_netd` (LAN shell), input and output bring-up tools |
| `player/tests/` | the tests, fuzzers, sim scripts (`testdata/sim_*.txt`), `prolink_interop.py`, `real_dir.py` |

**What a button does:** `mdj_keymap.h` says which button is which key, with SHIFT too. The 1 ms reader sees the press (`app_rd_step`,
`app_input.h`). A key that touches only the deck it acts on at once, by `act_deck_key` (`app_keys.h`, whose table `KEY_IS` says which keys
those are). Every other one goes to the main loop, where `app_input_drain` (`app_input.h`) sends it to the one that acts on it: the
browser's and the sources' keys to `app_browser_key` (`app_link.h`), TRACK SEARCH to `app_track_search` (`app_walk.h`), nearly every other
key to `act_key`. What the button does today stands in `docs/BRINGUP.md` §5, and in a DJ's words in [MANUAL.md](MANUAL.md): look there
before you give it something new.

**The way of a hot cue,** which surprises: from `act_deck_key` to `app_hot_press` (`app_beatsync.h`), for a deck that it starts has to come
in on the master's beat, and from there to `mdj_hot_press` (`mdj_deck_transport.h`), which moves the deck or stores the cue. With QUANTIZE
on it moves nothing on a deck that plays: `mdj_jump_ask` (`mdj_deck_beat.h`) times the jump, and the audio thread makes it
(`mdj_jump_render`, `mdj_deck_render.h`). `app_pads.h` only says which cue a pad stands for, and which cue points the decoder keeps ready.
The deck's own words, the clock, the ear, the shadow, a slot, stand explained at the head of `mdj_deck_state.h`.

**The way of a pulled stick,** which goes through four files: within a second the main loop sees that the device is gone
(`app_stick_probe`), and `app_stick_gone` lets its library and its mount go and takes the track's source offline (`app_stick.h`). The deck
plays on with what is decoded (`mdj_pcm.h`), 40 s at most. When that has run out, the main loop pauses it, and the screen says USB
REMOVED: PAUSED. With the stick back, `app_mount_stick` mounts it, and the decoder opens the track's file anew (`app_dec_step`,
`mdj_player.c`; `mdj_src_reopen`, `mdj_src_open.h`).

## 2. A machine for the gate
(`./check.sh`, §3, needs of this only Ubuntu 24.04 and the toolchain, and no root.)
- **Linux x86-64, Ubuntu 24.04** (`setup.sh` targets it), **as root**: the logger test chroots into the stock rootfs and binds one of the
  machine's own `/proc/sys` files read-only in a mount namespace of its own (so `/proc/sys/vm/dirty_expire_centisecs` must have two digits
  or more); qemu-arm must be registered with binfmt_misc with the F flag; the Pro DJ Link legs make network namespaces.
- **A virtual machine works; an unprivileged container does not.** An unprivileged LXC container cannot pass the gate (it refuses mknod and
  caps locked memory); a container works only if it is privileged and has binfmt_misc and network namespaces. On macOS or Windows, use a
  Linux VM.
- **Size.** Two cores and 8 GB are enough; a full run takes about three hours (release A65). Parallel jobs that copy the test
  stick and the corpus can fill a small disk: copy the corpus at most once, keep outputs small, and watch `df -h /`.
- **Toolchain:** `sudo bash setup.sh`, once. It installs zig 0.17.0 and zopfli 0.4.3 (**pinned: every image hash depends on both; never
  upgrade them**), qemu-user and binfmt, the gcc sanitizers, ffmpeg, the Python modules (ziglang 0.17.0, zopfli 0.4.3, pycryptodome 3.24.0,
  pillow 12.3.0, lief 1.0.0, pyrekordbox 0.4.4), the Spleen 2.1.0 font and clang-format 22.1.8. Then check:
  - `grep flags /proc/sys/fs/binfmt_misc/qemu-arm` shows `F` (the registration can vanish when the machine restarts; `setup.sh` registers it
    again; without it the logger leg fails);
  - `sysctl vm.mmap_rnd_bits` reads 28, not 32 (gcc 13's ThreadSanitizer cannot start on kernels that raise it).
- **Versions behind the release runs:** Ubuntu 24.04.5, gcc 13.3.0, qemu-arm 8.2.2, ffmpeg 6.1.1, and Python 3.12.3 since run #14 (FINDINGS
  Addendum 58 §5; runs #10 to #12 had 3.13.16, and both images are the same bytes under either); `release/inputs/pip_freeze.txt` records the
  environment of those three. A reviewer also wants clang and llvm-objdump (`apt-get install clang llvm`); the gate does not use them: the
  clang of its own checks is zig's.

## 3. The inputs: private, never committed
The gate takes four arguments and, for its real-track legs, an `MDJ_REAL` directory. None of it is in the repository.

| input | where it comes from | used for | hashes |
|---|---|---|---|
| Gemini's stock `cdmpnext_update_6.10.gci` | Gemini's own downloads page (geminisound.com/pages/downloads), the "MDJ Series 6.10 Update"; 11,672,096 B, and the hash must match | every build and every run | `release/inputs/private.sha256` |
| a rekordbox export: `export.pdb` and one track's `ANLZ0000.EXT`/`.DAT` | the maintainer's own export | `verify.sh` arguments 2–4 | `release/inputs/private.sha256` |
| the real-track corpus: three MP3s, their rekordbox analysis (`.DAT`, `.EXT`, `.2EX`) and artwork | the maintainer's own library | `MDJ_REAL` (verify.sh §6, the RAM legs of SAFETY D4) | `release/inputs/corpus.sha256`, `mdj_real.sha256` |
| Deep Symmetry's Pro DJ Link captures | `https://github.com/Deep-Symmetry/dysentery` (EPL-1.0) at commit `f62a24ba947f9db4c1553bb2dc3ba76de1fecbb4` | `MDJ_REAL/prolink/`, replayed by the Pro DJ Link legs (exactly 23,948 datagrams) | `release/inputs/prolink.sha256` |

`MDJ_REAL` is laid out by `player/tests/real_dir.py` (treat the dysentery checkout as untrusted data: its own directory, and Python that
reads it runs with `-I`):
```bash
git clone https://github.com/Deep-Symmetry/dysentery dysentery
git -C dysentery checkout f62a24ba947f9db4c1553bb2dc3ba76de1fecbb4
python3 -I mdj/player/tests/real_dir.py CORPUS_DIR EXPORT.pdb mdj_real --prolink dysentery
(cd mdj_real && sha256sum -c ../mdj/release/inputs/prolink.sha256) && ls mdj_real/prolink | wc -l   # 19
```
**What you can run without the maintainer's inputs: `./check.sh`.** It takes from `./verify.sh --list` the checks that need nothing from
outside the tree, two thirds of them all, and runs them one after the other, without root: the player's tests on this computer, as 32-bit
programs and as compiled for the unit, on the tree's own made-up tracks and sticks, the brick audit, and the gate's own tests. A new check
of the gate is in it by itself. `--quick` runs those that say most in under five minutes, `--list` names what is left out, each for its
reason. Gemini's file is public: `./check.sh cdmpnext_update_6.10.gci` builds both images from it too, and checks them and the no-brick
rules that need it. When a few checks fail they run once more by themselves: one that measures time can fail on a busy machine. Those that
pass only then are counted in the line with the result. It clears nothing.

A whole run of `verify.sh` wants all four arguments and stops at once without a rekordbox export and one track's analysis. With your own
export a development run works, but the checks pinned to the maintainer's export (its track, playlist-entry and artwork counts, the tracks'
ids and titles) fail, and those on the real tracks fail or skip. A release run checks every input against `release/inputs/` by name and
content, so only the maintainer's inputs clear an image.

**The gate runs on the public copy as it is** (release A60): `release/check_pins.py`, `player/tests/libscan.py` and three checks of
`verify.sh` tell it from the maintainer's tree by its marks: no `STATUS.md`, `HANDOVER.md`, `docs/DECISIONS.md` or `maint/`, and a
`THIRD-PARTY.md` at its top. On it, `libscan.py`'s allowances for the lines of the private inputs' manifests and of the gallery's two shot
names, whose names the export replaces, are withdrawn, so a name left there fails the scan; `scripts.parse` counts the scripts the copy
holds (36: `maint/`'s five are not in it), and `docs.current_release` reads the front page and this guide where they are in it. The gate
VM's lock tools, which `verify.sh` §0 runs, are in it (`tools/gatevm/`).

## 4. Day to day
Shell variables used below: `W=~/mdj-work` (a work directory outside the tree), `T=$W/mdj` (the tree), `IN` (where Gemini's file is), `X`
(the export).
- **Development run:** `cd $T && sudo MDJ_DEV=1 MDJ_REAL=$W/mdj_real ./verify.sh $IN/cdmpnext_update_6.10.gci $X/export.pdb $X/ANLZ0000.EXT
  $X/ANLZ0000.DAT`. It allows skips, clears nothing and exits 99 when nothing failed; otherwise the exit code is the number of failures.
- **Faster loops.** `./verify.sh --list nudge` names the checks with that word and what each needs, `./verify.sh --only nudge.arm` runs one
  with what it needs built first, and clears nothing (exit 99: no failure). Which tests look at a file, `grep -rl mdj_deck.h player/tests`
  says, and its own head. A check that fails says why and keeps its files; what each proves is in `docs/gate-checks.md`. A
  whole run needs 7 GB free in `/tmp`. The folder that a failed one leaves there holds copies of the tracks and the export it was given:
  delete it when you have seen what you need. By hand, write every output outside the tree: a run fails if the tree changed, and sim output
  made from real tracks must never reach the repository. Examples:
  - the deck tests: `cd $T/player && gcc -O2 -std=gnu11 -Wall -Isrc -o /tmp/deck_test tests/deck_test.c -lm && CUE_EXT=$X/ANLZ0000.EXT
    /tmp/deck_test`
  - the host player and its simulator, on the synthetic fixtures:
    ```bash
    cd $T/player && MAD="$(echo src/mp3/{bit,fixed,frame,huffman,layer12,layer3,stream,synth,timer,version}.c)"
    gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o /tmp/mdj_player src/mdj_player.c $MAD -lpthread -lm
    mkdir -p /tmp/sim && D=$T/player/tests/testdata
    (cd /tmp/sim && /tmp/mdj_player --sim out.raw $D/sim_session.txt --shots /tmp/sim \
        --track $D/synth_caseD_lame.mp3 $D/synth_caseD.DAT $D/synth_caseD.EXT)
    ```
    `out.raw` is what it played, 16-bit stereo at 44.1 kHz (`ffmpeg -f s16le -ar 44100 -ch_layout stereo -i out.raw out.wav`), and each `.ppm`
    in `/tmp/sim` a screen, which an image viewer opens. `--stick DIR` gives it a stick layout, and `--mlock` with `RAM label` reports the
    locked RAM.
  - the ARM builds: `verify.sh` §2, or `release/build_images.sh`;
  - CPU cost: exact ARM instruction counts under qemu with `player/bench/armcount.sh`, judged at 360 MHz and one instruction per cycle (the
    first unit runs at 454.74 MHz, about 26 % more);
  - Pro DJ Link on a real network: `sudo python3 $T/player/tests/prolink_interop.py PLAYER STICK WORKDIR` (`--arm`: the ARMv5 build under
    qemu; `--tsan`: a ThreadSanitizer build); WORKDIR outside the tree.
- **The player's own source** is one program: `player/src/mdj_player.c`, which includes all the rest. `player/src/dj/` is the player: the
  program's parts, `app_*.h`, which alone know its state, `app_t` (in named parts, each with its owner in its comment), and below them the
  deck, the tracks, the sync and LINK. `player/src/common/` is what a program without a deck could use as well: the sound card, threads,
  files, the screen, the buttons and lights. Nothing in it takes anything from `dj/` (the check `source.folders`). A file that had grown
  too long is a list of its pieces, with a word on each: `app_sync.h`, `app_load.h`, `app_screen.h`, `mdj_deck.h`, `mdj_library.h` and
  `mdj_src.h`; whoever needs the deck includes `mdj_deck.h`, never a piece. Each file says at its head what it holds, a part of the program
  also which thread runs what. An include says the folder: `"../common/mdj_fb.h"` in `dj/`, `"dj/mdj_deck.h"` in a test. Nothing in it is there
  for a test alone: a function that no way from `main` leads to, or a field that nobody reads, goes; what a test asks of a file besides
  stands in `player/tests/only_tests.h`.
- **The layout** of the player's C and of its tests is `tools/format.sh`'s: one step a line. Run it before a commit; `source.format` names
  each file that is not laid out so. A comment stands above the lines it speaks of, or behind the one short line it speaks of. It is
  filled anew when a line of it is wider than 120, and a list in it then runs together: break the lines of a list yourself.
- **Warnings.** Expect a few gcc warnings with `-Wall` on the host builds (`-Wstringop-overflow`, `-Wformat-truncation`). The gate does
  not fail on them; its sanitizer and fuzz legs catch real overflows. Change code for a warning only with evidence. clang's plain
  warnings on the player are held (the check `clang.warnings`): a new one fails the gate until it is mended, or accepted with its reason
  in `player/tests/clang_check.py`.
- **The compiler holds two more rules** (`clang.deck_lock`, `clang.audio_thread`): the deck is touched only with its lock held, and the
  audio thread allocates and prints nothing. A new function that touches the deck says who holds the lock, with a mark of
  `player/src/common/mdj_marks.h` on the line above it; the marks are nothing to a build. A name for the deck ends with the lock:
  whoever needs the deck behind an unlock takes it anew, `d=a->dk.deck` (`source.deck_past_lock`).
- **Conventions:** every fix comes with a test that fails without it, run as `verify.sh` runs it: on the host, under ASan+UBSan (TSan when
  threads are involved), as 32-bit and as ARMv5 under qemu. A test in C says what it finds with `CHECK` and ends with `verdict()`, both of
  `player/tests/check.h`: a failure names its file and line. A new file of the player says at its head, in one sentence, what it
  holds; `cd player && python3 -I -B gen/mkreadme.py` puts that into `player/README.md`. A script of `firmware/` or `tools/` gets its row in
  `README.md` (`verify.sh` §10 checks both). A button, a message or a screen that changes takes [MANUAL.md](MANUAL.md)
  along: `python3 -I -B tools/manual/buttons.py . --write` makes its button table anew, `python3 -I -B tools/manual/pictures.py . --write`
  its pictures. Each change set is an Addendum in `docs/record/` (§9 below). A check of `verify.sh` has a name and its text in
  `docs/gate-checks.md`, whose head has the pattern for a new one; call it by that name, never by a line number.
- **Principles.** Each of these cost something once, and a reviewer checks a change against them:
  - One step a line, short functions, names that say what they hold. A comment says what holds now and why, then gives one pointer to the
    record (below).
  - A size or a place that comes from a file or the network is unsigned, 64 bits wide, and checked against what is left before it is used.
    Never `long`: it has 32 bits on the unit.
  - One way to do a thing: look for the helper that exists before writing one.
  - Work that moves to another thread takes along what watched, held and checked it before.
  - Measure before building, and check the measure itself. Say only what was seen.
  - Test what the player does, not how its source is written, and on the screen what the DJ should see. Every part of a fix has a test that
    fails without that part. A check of the source is the last resort, and it asks for words, never for lines (`docs/gate-checks.md`, its
    head).
  - A failure says why and keeps its evidence. Nothing private leaves a run's own folder.
  - One fault found: look for its whole kind before calling it fixed. One fact, one place.

### How a note in the code is written
A note is for somebody who stands at this line and wants to go on. It tells him what the line does not say by itself, and nothing else. A
note that is right, short and plain stays as it is.

- **What it says, in this order.** What holds now, in the present tense. Then why: what would go wrong otherwise. A figure that was
  measured stays, with its unit and with what it was measured on. Then, as the last thing, one pointer to the record: `DECISIONS Q217`
  where Sander chose it, else `FINDINGS Addendum 86 §14`. One to a thought, and none where there is nothing more to read there. A line
  that keeps a rule of the contract names that rule as well: `(SAFETY D5)`.
- **What it leaves out.** History: what it was before, who found it, in which review, in which test player, since when. Git and
  `docs/record/` have it. A release or a test player is named only where the reader needs it: a log of A59 has other lines. What the code
  says: a number that follows from the line below, a name put into words. What stands at the file's head already, or at the function that
  is named. Sander's own words stand in `docs/DECISIONS.md`.
- **The words.** Plain ones. One thought a sentence, seldom more than 30 words, and no brackets in brackets. Not "since", "until then",
  "as before", "now", "no longer": they tell a story. A function or a file is named where the reader has to go there. A whole note stands
  in brackets only where it is an aside to the note above it. "Measured on the unit", "on the model", "read in the code", "a guess": say
  which.
- **A file's head.** Its first sentence says what the file holds, in 170 characters at most: `player/gen/mkreadme.py` puts it on the
  player's page. Then how it works as a whole, which thread runs what, and what it does not do. Whoever reads the head can use the file.
- **Before you write,** read the code, not the note. An old note can be wrong, and a wrong one is worse than none.

## 5. The safety rules every change keeps
`docs/SAFETY.md` is the contract: every rule names the check that enforces it, almost all in `verify.sh`. A rule changes only when a new
fact about the unit requires it, and `docs/FINDINGS.md` records that fact.
- **Only STOCK or CLEARED images go on a unit**, and only at their `docs/BRINGUP.md` step (SAFETY A6). Building an image does not clear it.
  Never hand anyone an image that `docs/RELEASES.md` does not list as STOCK or CLEARED, not even "to try".
- **Development players count too.** BRINGUP §5 has two ways to run a player without flashing: `MDJ/mdj_player` on the stick, and
  `tools/mdj_net.py deploy`. Hand one to a tester only when the add-on already runs on that unit (BRINGUP §5, stage 3), the binary comes
  from a tree whose `verify.sh` run had 0 failures (the brick audit and the ARMv5 syscall audit included; a development run is enough), and
  the tester is told it is not cleared and how to drop it (delete `MDJ/mdj_player` and power-cycle; a pushed build falls back to the baked
  player after three early crashes).
- **Every image keeps the way back to Gemini's firmware.** Whatever replaces Gemini's parts keeps a way to flash Gemini's stock firmware
  back; today that is the stock app's SHIFT + USB update.
- **Nothing that runs on the unit writes anything persistent outside the stick:** no NAND, MTD or UBI, no fuses, OTP or the ROM's persistent
  bits, no `/dev/mem`, no regutil or kobs-ng writes, no reboot, no writes under `/proc` or `/sys` (SAFETY C1–C5, D1).
  `firmware/brick_audit.py` enforces it and plants 209 violations to prove it catches them.
- **The boot path changes only with an independent review** (SAFETY G2), and its static rules and selftests must still pass. The boot path
  is `firmware/addon/mdj_addon.sh` (the add-on's rc.local block), `firmware/instrument/mdj_logger.sh` (v2's), `player/boot/mdj_checker.sh`
  and `checker_wrapper.sh`, the builders, `firmware/sbv2_pack.py` and `firmware/initramfs_rebuild.py`. The same goes for the gate's own
  checkers (§7). A boot-owning player image stays NEVER FLASH.
- **Never weaken the gate:** no new skip, no dropped leg, no loosened grep or tolerance; the selftests' plant counts are pinned. A run must
  leave the tree as it found it (checked). A development run (`MDJ_DEV=1`) never clears anything.
- **The cleared images bake files; edit them only to re-clear.** The v2 image bakes `player/onbox/mdj_probe.c` (with
  `player/src/atomics_mt.c`), `firmware/instrument/mdj_logger.sh` (its rc.local block), `player/boot/mdj_checker.sh` and
  `checker_wrapper.sh`. The add-on bakes `firmware/addon/mdj_addon.sh`, the checker, the logger (as `mdj_report`), the player (which links
  `atomics_mt.c`), and `mdj_netd`, `mdj_input_test` and `mdj_output_test` (which link `player/src/atomics.c`). An edit to `atomics_mt.c`
  moves both images, one to `atomics.c` the add-on only.
- **The image has a hard cap.** The initramfs gzip may be at most 7,342,846 B (the stock slot, which cannot grow without moving the kernel
  behind it); the add-on has about 13 KB of room left (release A65, `docs/FINDINGS.md` Addendum 110 §7). Measure before adding anything the
  add-on bakes, and measure **by building**, never by adding up source bytes: compression is not additive (a change that added 936 B to the
  player made the room larger; taking 39 B out of the logger cost 551 B). The builders fail closed, so an overrun is a failed build, not a
  bad image; but no leg pins the room.
- **The player's real-time audio thread never allocates and never takes a lock that can spin** (SAFETY D5). Since release A59 it never
  prints either: stdio's lock has no priority inheritance; its lines go to the main loop through `mdj_aulog.h` (Addendum 82 §3). Every page
  of the player is locked into RAM (`mlockall`), so the RAM budget is SAFETY D4.
- **Never blank the display:** FBIOBLANK with a nonzero value or TIOCL_BLANKSCREEN oopses the stock kernel's panel driver, and the LCD stays
  dark until a power-cycle (SAFETY D1).
- **The `/dev/keyb` key words are resistor-ladder codes, not bitmasks** (`docs/HARDWARE-ABI.md`).
- **Pro DJ Link** uses UDP 50000–50002 only and sends only what a CDJ sends; what arrives can change only the sync state (D7). The LINK file
  service serves only `Contents/` and `PIONEER/`, read-only (D6). Settings and cue write-back go to the stick only, never with `sync()`
  (D3): each file replaces the old one in an order a pull cannot break.
- **Licences and private data.** Never commit or publish Gemini's firmware or anything taken from it, Pioneer's software, a listing of its
  code, an address in it or a picture of a CDJ's screen, anyone's music or rekordbox data, or Deep Symmetry's captures. A unit's reports
  (`MDJ_DEBUG/`), its diag folders and screenshots of a real library stay outside the tree: a v2 report carries Gemini's firmware
  (`fw_copy0.sb`, `fw_copy1.sb`, `mtd0_boot.bin`). `.gitignore` keeps them out of version control. Keep the
  vendored licences (`THIRD-PARTY.md`; the maintainer's tree has it in `maint/github/overlay/`). libmad is GPL-2.0-or-later, so the player
  binary is GPL. Keep `player/src/mp3/COPYING`, `player/src/LICENSE.spleen` (BSD-2) and `dr_flac.h`'s public-domain notice. Since the fifth
  test player the keylock, `player/src/dj/mdj_keylock.h`, is a port of SoundTouch 2.4.1's TDStretch (Olli Parviainen; LGPL-2.1-or-later, which
  LGPL-2.1 §3 lets the GPL player carry): keep its licence notice and its dated list of changes in the file, and the licence's text,
  `player/src/COPYING.soundtouch` (FINDINGS Addendum 76 §1). The vendored code in `firmware/imgverify/` (Rockbox's sbtools, tomcrypt, Linux
  2.6.31's initramfs code with its gunzip) keeps its licences: see the table in `firmware/imgverify/README.md` and the file headers.
- **Untrusted data:** anything downloaded or extracted goes into a directory of its own, and Python that reads it runs with `-I`.

## 6. The release process
A change reaches a unit in this order; `release/` turns the mechanical steps into commands. A release is done when all eight steps are.
1. **Change and test.** Each fix gets a failing-first test; `verify.sh` gets a leg when a SAFETY rule depends on the fix.
2. **Write it up:** the addendum, a new file in `docs/record/`, and its line in `docs/FINDINGS.md` (placeholders for the hash and the run
   number are fine for now), and the README rows.
3. **Independent review** (G2). A reviewer who has not seen the work (a person, or a fresh agent with no history) gets a read-only snapshot
   of the tree, the previous release's tree and the draft addendum, and returns findings, most severe first (blocker, high, medium, low,
   note), each with the place, a concrete failure scenario and the evidence. In order of importance: anything that could brick the unit or
   write anything persistent outside the stick (which image members change, against the build scripts and `verify.sh`); the changed code
   (threads, shared state, overflow, error paths); whether each new test would fail on the old code; the gate's new or changed legs (a leg
   that can pass vacuously, a FAIL a grep for success words could match, an exit code ignored, a failure turned into a skip); and the
   draft's claims (sizes, counts, margins, timings). The reviewer works in its own directory, never changes the trees, may run single tests
   (not `verify.sh` whole) and never beside a release run. Every finding is fixed, with a test that fails without the fix, or answered, in
   the addendum.
   - Mandatory for any boot-path change and any change to a gate checker. One full review per material change; if it finds nothing above
     low, its lows are fixed and recorded without another round (a fix to a test or a checker gets one check by a fresh reviewer, and the
     release run re-checks everything); anything medium or worse is reviewed again.
   - A boot-path change also gets a second-opinion review by a different reviewer (another model or person) and a one-page, plain-language
     go/no-go note for the owner: what changes, what could go wrong on the unit, what protects it.
   - When a round changes a gate checker, a coverage claim is swept against every mutation list the reviews have produced, not only the
     round's own; the claim, its counts and what stays unpinned are written once, in the check's text in `docs/gate-checks.md`, and the
     checker's docstring and its README row point there.
4. **Build:** `release/build_images.sh STOCK.gci OUT_DIR [PREVIOUS_ADDON.gci]`. It checks the cross-build is deterministic and prints each
   image's sha256 against the pins in `verify.sh`; with the previous add-on given, it lists the members that differ (a player-only release
   shows `usr/bin/mdj_player` and `etc/mdj_build.txt`, and an on-box tool too when a header it compiles changed: `usr/bin/mdj_input_test`
   with `mdj_keymap.h`, as in release A63). Exit 0: both images match their pins; exit 3: an image differs (expected for a new release until
   step 5).
5. **Pin:** the new hash in `verify.sh` (`V3_SHA`, and `V2_SHA` if v2 changed) and its PASS texts, `README.md`, `docs/SAFETY.md` §4, the
   `docs/BRINGUP.md` §5 check, in the maintainer's tree `STATUS.md`, and `docs/RELEASES.md` (the new row CLEARED, the old one WITHDRAWN with
   a sentence on why; it counts only once steps 6 and 7 pass, and until then nothing is delivered and no commit with the new row is pushed;
   revert it if the release is abandoned). `python3 -I -B release/check_pins.py` must print `PINS CONSISTENT`. In the maintainer's tree it
   also reads `STATUS.md`, `HANDOVER.md` and `AGENTS.md`; the public copy, which leaves them out, it recognises by the marks named in §3,
   and checks without them; any other tree that lacks one of them it refuses (`release/check_pins_test.py`). The figures that change with
   each release, the room in the image above all, have their place in `STATUS.md` and, for this guide, in one sentence of §5, which the
   check `docs.current_release` holds to the release.
6. **Release run:** `sudo release/release_run.sh N WORK_DIR STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT MDJ_REAL_DIR`. It checks every input
   against `release/inputs/` first, and must end `== done: 0 failure(s), 0 skip(s)` with every leg required (`MDJ_CLEAR=player`, `MDJ_REAL`
   with `prolink/`). Runs are numbered (`docs/RELEASES.md` names the run that cleared each release); after a failure, fix, rebuild, re-pin
   if a hash moved and run again with the next number. Don't touch the tree while it runs, and give it the machine to itself: the Pro DJ
   Link legs are timed (no builds, no interop or other network-namespace tools beside it, no git command that rewrites the work tree). If a
   timed leg fails, rerun it on an idle machine with the next run number. Never widen its tolerance.
7. **Finish:** `release/finish_release.sh N WORK_DIR OUT_DIR DELIVER_DIR verify_addon.txt` (the last argument names the log:
   `verify_addon.txt` only for the run that clears a release). It re-checks the run, the PASS line of every check by its name, the pins and
   that the tree is unchanged, writes the run into `logs/` with its header, zips the project and puts both images, the zip and `SHA256SUMS`
   in `DELIVER_DIR`. The zip always unpacks to `mdj/`, whatever the tree's folder is called.
8. **Deliver and report:** the images and the zip with their hashes, the gate result and the next step on the unit.

What each kind of change costs:

| change | images it moves | also needs |
|---|---|---|
| `player/src/**` (incl. libmad), except `atomics.c` and `atomics_mt.c` | the add-on (`V3_SHA`): the player; six headers also the on-box tools that compile them (`mdj_input.h`, `mdj_keymap.h`: `mdj_input_test`; `mdj_lights.h`, `mdj_jogring.h`, `mdj_devguard.h`, `mdj_thread.h`: `mdj_output_test`) | review; the size budget |
| `player/onbox/mdj_netd.c`, `mdj_input_test.c`, `mdj_output_test.c` | the add-on | a review; the size budget |
| `player/onbox/mdj_probe.c` | v2 (`V2_SHA`) | v2 cleared again; a review |
| `player/src/atomics_mt.c` | v2 (the probe) and the add-on (the player) | both cleared again; a review; the size budget |
| `player/src/atomics.c` | the add-on (the three on-box tools) | a review; the size budget |
| `firmware/instrument/mdj_logger.sh` | v2 (its rc.local block) and the add-on (`mdj_report`) | boot path: a mandatory review; `static_rules.py` and its 37 mutations, `test_logger.sh` |
| `player/boot/mdj_checker.sh`, `checker_wrapper.sh` | both images for the checker; v2 alone for the wrapper | boot path: a mandatory review; the boot emulator (`checker_test.sh`, 97 checks in each shell) and the boot soak, on a machine that can mknod; a new v2 on-box dry run |
| `firmware/addon/mdj_addon.sh`, the builders, `sbv2_pack.py`, `initramfs_rebuild.py` | whatever they build | boot path: a mandatory review; the static rules and selftests |
| `verify.sh`'s build lines (`ARM`, `PLAYER_ARM`, `MAD`) and their copy in `release/build_images.sh` | both images (a flag changes the bytes) | the two files kept identical; a review; both cleared again |
| the gate's own checkers: `verify.sh`, every file or check a "Checked by" line in `docs/SAFETY.md` names, with the tests behind that check, every checker FINDINGS Addendum 58 §3 lists (`replace_order.py` and `stall_check.py` among them), `firmware/extract_rootfs.sh`, `firmware/imgverify/`, `firmware/kobs_imgverify.sh`, `firmware/test_firmware.py`, `firmware/packing_check.py`, `tools/mdj_report_check.py` and `test_report_check.py`, `player/tests/probe_tick_test.py` and `probe_tick_shim.c`, `release/release_run.sh`, `finish_release.sh`, `manifest.sh`, `check_pins.py` and its test `check_pins_test.py`, `finish_test.sh`; `tools/shparse_check.py`; `tools/gate_checks.py`, `gate_shell.py`, `gate_why.py`, `gate_private.py` and their test `test_gate.py`; `player/tests/clang_check.py` with `src/common/mdj_marks.h` and `tests/marks_calls.h`, `reach_check.py`, `principles_check.py`, `files_check.py`; `player/tests/csrc.py`, `source_words.py` and its list, by which the gate reads the player's source; `tools/format.sh` with `.clang-format` and `.clang-format-ignore`; `player/tests/libpin.py`, `libscan.py`, `real_tracks.py`; `tools/vm_quiet_check.py` and the gate VM's lock in `tools/gatevm/` (`vm-exclusive.sh`, `install.sh`, `patch_emulator.sh`, `test_gatevm.py`) | none | an independent review; their selftests and pinned counts still pass; never loosened |
| documents, tests, the other `tools/` and `release/` files | none | the gate still runs (the documentation leg; the tree unchanged by the run) |

## 7. What `verify.sh` runs
Every check has a name, and `docs/gate-checks.md` says what each proves, in the order they run. This is the outline.

| § | what |
|---|---|
| 0 | before anything, the gate VM's exclusive lock, where it is installed, and `tools/vm_quiet_check.py` (never the CDJ emulator beside a gate run: exit 75, no leg run, while it or its build runs; a machine without the lock or the emulator passes); the inputs and the toolchain: the stock file's hash, the lock's check and tools tested on temporary copies (`vm_quiet_check.py --selftest`; `tools/gatevm/test_gatevm.py`, 76 cases as root), the installed copies equal to the tree's where they are installed, zig 0.17.0, the stock rootfs unpacked with the kernel's own code, qemu; and the gate itself: `verify.sh` tried on planted checks, every check's name and text, no test that nothing runs |
| 1 | the no-brick gates: the brick audit with its 209 plants and 6 harmless lines, the flash-tool list against the stock rootfs, the static rules of the logger (37 mutations) and of the add-on block, with their mutation selftests |
| 2 | the ARMv5 cross-builds (deterministic) |
| 3 | both images built and byte-identical to their pins, the player test image, the builders refusing what they must, member checks against stock, the boot ROM's rules, the independent verifier (Rockbox sbtoelf, the 2.6.31 unpacker), the unit's own updater under qemu, the report checker |
| 4 | the instrumentation logger as the box runs it, in a chroot of the stock rootfs |
| 5 | the player on the host: deck, scratch, sync, LINK, Pro DJ Link, the output clock and the other tests, the sim sessions, sanitizers, the no-allocator rule, the audio, display and button tests, the device path's start in order, the probe under a model of the unit's scheduler; and what the compiler holds on every path of the source: the deck's lock, the audio thread's rule, clang's warnings, what the two real-time threads can reach |
| 6 | the real rekordbox export (`MDJ_REAL`): real tracks, artwork, the stick layout, the RAM budget (D4), the Pro DJ Link captures, the network interop, the skipped-beat sessions, cue write-back on a stick copy, the keymap file, the stick write paths |
| 7 | the player as 32-bit (ILP32, like the target) |
| 8 | the ARMv5 binaries under qemu-arm: the tests, the atomics as the unit runs them, the player on a real network, the syscall audit, the image's input tool and probe |
| 9 | the CPU budget on the ARM926: exact instruction counts; and after it, in groups with a heading of their own, the checks added since test player 5 |
| 10 | the documents (every file listed, the manual's button table and pictures) and the tree left unchanged by the run |

The last line says for which images the gate holds: the instrumentation image on any release run; the add-on image (it carries the player)
only on a run with `MDJ_CLEAR=player`, which makes the player legs required.

## 8. Lessons that cost time
- zig cc treats `-c` with `-Wl,--gc-sections` as a relocatable link that keeps nothing: that is why there is a `PLAYER_ARM_C` line for `-c`
  compiles. `-Oz` is the same as `-Os`.
- zig 0.17's malloc spins on `__sync` byte locks. On ARMv5 those are libcalls into the project's helpers, and the arguments arrive without
  being extended: use `uint32_t` parameters with explicit masks, and return zero-extended values. The real-time thread must not allocate.
- The image cap is real: a first gate run once found both images over it.
- The qemu binfmt registration can disappear between sessions (§2).
- `memcmp` on a padded struct fails at `-O2`: compare the fields.
- `pkill -f <pattern>` can match your own shell command and kill it.
- `python3 -I` ignores `PYTHONDONTWRITEBYTECODE`: use `-B` (as `release/` does) or set `sys.dont_write_bytecode`. Otherwise an import writes
  `__pycache__` into the tree, and a release run then fails its last leg.
- Start a release run only on the final tree, on an otherwise idle machine: the Pro DJ Link legs are timed, and under qemu they have little
  slack (an ARMv5 leg once failed with other builds beside it, and passed alone).
- `verify.sh`'s tree check leaves out `./.git`, so the tree can be a git repository; still run no git command that rewrites the work tree
  (checkout, switch, stash, reset, merge, rebase) while a release run is going.
- File modes count in the tree hash, and git keeps only the executable bit: keep files at 644 or 755.
- zig cc's cache can hand one tree's object to another: a scratch source built with relative `-I` paths from two copies of the tree, one
  after the other, got the first copy's object, the arguments and the main file being the same and the header dependencies recorded under
  the first copy's paths (test player 6d's check measured 6c's fill step that way). Build a scratch file from two trees with absolute `-I`
  paths, or clear the cache between them. `verify.sh` is not affected: its sources lie inside each tree (Addendum 82 §2).
- A test that times one gap of an ordinary thread fails when the machine holds that thread off the CPU, and says nothing about the code.
  Count what the code decides, and time rates, not single gaps: `reader_test` [11] since test player 6d, [13] since release A59 (Addenda 81
  §6, 82 §4).
- `boot_harness.sh` copies the host's applets into its stub directory: a stub written there with `> "$B/x"` must never land on a link to the
  host's binary (it once replaced a container's `/usr/bin/mknod`). Copy, never `ln`; and treat a container's boot-emulator result as
  iteration, the gate machine's as the evidence.

## 9. The record
- **`docs/record/`** is the research log: how every fact was established, a file an addendum (`A076.md` is "FINDINGS Addendum 76"), and
  **`docs/FINDINGS.md`** its index, a line each: what it is about and what became of it. Each change set is an Addendum, written like the
  others: what changed, how it was checked, the review and what it changed, the image and the gate.
- **What holds now and how it came about stand apart.** A working document (this guide, `docs/SAFETY.md`, `docs/BRINGUP.md`, `README.md`)
  says what holds, why, and where it is checked. What is finished moves to `docs/record/` word for word: in the maintainer's tree
  `maint/moved.py COMMIT` shows that no sentence was lost, and `maint/record.py check` that every addendum has its file and its line.
- **Decisions are recorded as they were made**, and the record credits the owner only with what he decided.
- **`README.md`** keeps the layout and the script tables (`verify.sh` §10 checks the scripts are listed); **`player/README.md`** has a
  line for each file, out of the file's own head (checked too).
- **The pins stay consistent** (`release/check_pins.py`): every document that names an image names its pinned hash, and a withdrawn hash
  appears only on a line that says so.
- **`docs/RELEASES.md`** lists every firmware file ever built, by sha256 and status: STOCK, CLEARED, WITHDRAWN, NEVER FLASH, TEST ONLY.

## 10. Open work
In order: what release A65 has not shown on a unit yet (`docs/FINDINGS.md` Addendum 110 §6: START TIME and STOP TIME, old cue lists put
right, a recording of both units' sound); BEAT SYNC with a real CDJ (BRINGUP §6b: the DAC offset is the one figure no test here can know);
the Pro DJ Link media layer, once AlphaTheta's security fixes are out; the LINK file service (unauthenticated and bound to every interface:
bind it to the LINK port, give it a token, or make sharing opt-in); later, two add-ons (an everyday one without the development tools, and
a development one); and, long term, a firmware of the project's own, which first needs a recovery path proven on a unit without opening it.

## 11. Words used in this project
- **stock**: Gemini's firmware 6.10 and its app `cdmp_next`.
- **the checker** (`mdj_checker.sh`) and **the wrapper**: the boot-time logic that decides between stock and the player.
- **the hatch**: a way back to stock that needs no screen: an `MDJ_STOCK` file on a stick, or SHIFT+EJECT held 3 s.
- **the markers**, files or folders on a stick: `MDJ_PLAYER` opts into the player; `MDJ_NET` into the LAN shell (its first line is the
  token); `MDJ_STOCK` hands the unit back to stock; `MDJ_DEBUG` takes the v2 report; `MDJ_DIAG` the first-boot diagnostics; `MDJ_READONLY*`
  (any case or extension) stops cue write-back and settings writes.
- **the stick files**: `MDJ/mdj_settings.txt` holds the settings, `MDJ_KEYMAP.txt` the button map.
- **the gate**: either `verify.sh`'s release run (G1 in SAFETY §3) or the v2 report's items G1–G5 (SAFETY §4).
- **A–G**: the rule families in SAFETY §3. **F**: the serial console (not used). **G**: the shelved recovery rehearsal. **H**: the opt-in
  player, realized as the add-on.
- **LINK**: the MDJ-900's network port, used for MDJ-to-MDJ beacons and file sharing.
- **Pro DJ Link**: Pioneer DJ's and AlphaTheta's network protocol. The sync layer is done; the media layer (dbserver and NFS) is not.
- **ANLZ** (`.DAT`, `.EXT`, `.2EX`): rekordbox analysis files. **pdb**: `export.pdb`, the Device Library.
- **the sim**: `mdj_player --sim`, the player on a PC driven by a script.

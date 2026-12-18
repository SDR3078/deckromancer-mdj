# Gemini MDJ-900 / MDJ-1000 firmware — reverse-engineering findings

> **Addenda 1–57, closed, are in [`docs/FINDINGS-archive.md`](FINDINGS-archive.md)**, moved there unchanged on
> 2026-11-15 (Sander's decision, `docs/DECISIONS.md` Q66), **and Addenda 58–89 in
> [`docs/FINDINGS-archive-2.md`](FINDINGS-archive-2.md)**, moved there unchanged on 2026-12-17 (Q265): a reference to
> "FINDINGS Addendum N", here or anywhere in the project, means the first archive for N up to 57 and the second for N from 58 to 89. [`docs/DECISIONS.md`](DECISIONS.md) has every question put to Sander
> since 2026-10-19 with his answer, in the question's words and his, and, chosen by Claude, his decisions in the chat.

Input: `cdmpnext_update_6.10.gci`
sha256 `d0983e3f34da41b7f80fc0355935639f7144dc7366fe0973eec08c24844ab630`, 11,672,096 bytes.

## TL;DR
The firmware is **fully unpacked**. It is a Freescale/SigmaTel **SB v2 BootStream**
encrypted with the **all-zero AES key** (no secure-boot fuses blown — an inference: a second key slot exists; corrected in Addendum 57 §3), so it can be both
read *and* repacked/reflashed through the stock USB updater. Inside is a complete
**Linux 2.6.31** system for a **Freescale i.MX23 (STMP378x, ARM926EJ-S / ARMv5TE)**,
rootfs **UBIFS on NAND**, built with **Freescale LTIB** (gcc 4.1.2 / glibc 2.5). The DJ
application is `/usr/bin/cdmp_next`.

## Container format (SB v2)
- Magic `STMP` @0x14, version 1.1. `image_blocks(729506) x 16 = 11,672,096` = exact file size.
- Header SHA-1 verifies. One bootable section; two key slots.
- **AES-128-CBC**, IV = first 16 bytes of the file. Key-encryption-key (KEK) = **16x 0x00**,
  matched key-dictionary slot 1 via its CBC-MAC. Unwrapped data key (DEK) =
  `ffaedb39a4bddb4b6b4a254fb3a3e9fe`.
- Reproduced in pure Python in `sbv2_unpack.py` (mirrors Rockbox `sbtools/sb.c`). Two
  independent correctness oracles are checked before trusting the key: the header SHA-1
  and the per-key CBC-MAC.

## Boot stream (i.MX23 bootlets)
Decrypted section is a classic i.MX23 LOAD/CALL/JUMP stream (see `artifacts/loadmap.txt`):
small SDRAM/boot-prep stages, then
- `LOAD 0x50d00000` (~260 KB) — secondary stage / params.
- `LOAD 0x40008000` (~11.4 MB) — the Linux **zImage** (canonical i.MX23 load addr), whose
  gzip payload decompresses to a ~19 MB **initramfs = the whole rootfs**.
- `JUMP 0x2000`.

## Platform
- **Kernel:** `Linux 2.6.31-626-g602af1c (gcc 4.1.2) #5820 PREEMPT Mon Dec 14 19:51:52 MSK 2020`.
- **Root:** `root=ubi0:rootfs rootfstype=ubi` (UBIFS on NAND); UBI/LCD/USB/NTFS/CIFS drivers. (Wrong: the root is the built-in initramfs; corrected in Addendum 57 §3.)
- **Build system:** `/etc/ltib-release` -> Freescale LTIB, `Release dir=/home/<user>/ltib_cdj700mk2`,
  App version 9.1.1. Internal platform name is **"cdj700mk2"** — the Gemini CDJ-700 MK2 /
  cdmpnext lineage shared across the MDJ series. "MSK" timestamps suggest a Russian ODM.
- **Boot flow** (`/etc/inittab`): busybox init -> `/etc/rc.d/rcS` -> `cdmp_supervisor` ->
  `cdmp_next` (+ `cdmp_next_checker.sh` watchdog). Note `::respawn:-/bin/sh` — a respawning
  console shell, i.e. almost certainly a **root shell on the UART**. The image also ships
  `create_ubi.sh`, `nfs_init.sh`, `netmount.sh`, `exportfs.sh`, SMSC USB-ethernet modules —
  this is effectively the **factory/dev image**, which is ideal for us.

## The DJ app: `/usr/bin/cdmp_next`
- ELF32 ARM, EABI4, **ARMv5TE soft-float**, dynamically linked (`/lib/ld-linux.so.3`), stripped, 3.99 MB.
- Links: ALSA (`libasound`), `libxml2`, `glib-2.0`/`gio`/`gobject`, `libstdc++`, `liblzo2`, glibc 2.5.
- Capabilities visible in strings:
  - **Audio:** ALSA master playback + **USB-audio capture** ("audio master usb capture"),
    dual USB (`USB1`/`USB2`), so it is also a USB audio interface.
  - **Control:** full MIDI + HID stack — source files `MIDI/Controllers/HID.cpp`,
    `CtrlMIDI.cpp`, `HID_Device.cpp`, `SoundStreams.c`; events like `CU_EV_MIDI_*`.
  - **Hardware nodes:** `/dev/wheel` (jog), `/dev/vfd` (display), `/dev/keyb`, `/dev/hid`,
    `/dev/fb0`, `/dev/sg%d`, `/dev/sr` (USB storage / CD).
  - **Library format:** Gemini **vCase** (`GEMINI/.db/`, "vcdb", `/Analysis/BeatGrid/Data/FirstBeat`) —
    *not* rekordbox.
- Other on-box tools: `cdfs_next`, `cdtdump`, `kobs-ng` (writes the NAND boot control block).

## What this unlocks (and the one real limit)
Can we literally "flash rekordbox OS onto it"? **Almost certainly not as rbp.** The Pioneer
rekordbox player (`rbp`, as ported in rblive4/rbtv) targets **ARMv7** (Rockchip RK3288,
Cortex-A17). The MDJ-900 is **ARMv5TE** (ARM926) — ARMv7 soft-float binaries use
movw/movt and other instructions that fault on ARMv5. Running the stock rbp here is not
realistic (only testable for certain if we had the rbp binary and its build attrs).

What *is* newly possible, and arguably better for the translation-layer project:
1. **Own the box.** Zero-key SB means we can modify the rootfs and repack a valid `.gci`
   that the stock updater will flash. Full custom firmware.
2. **Hackable ARMv5 Linux audio appliance** with jog/VFD/pitch + ALSA playback + USB-audio
   capture, and a MIDI/HID userland already present. Reproducible toolchain (Freescale LTIB,
   gcc 4.1.2, glibc 2.5, ARMv5TE softfp).
3. **Two routes for the rekordbox-port rig** (replacing the "need a CDJ-1000MK3 on the bench"):
   - *No reflash:* reverse the MIDI/HID protocol out of `cdmp_next` and use the stock
     firmware as a **control surface** that drives rbp on a proper ARMv7 box (Chromebit /
     SC Live), exactly like rbtv drives the engine from a DDJ-400.
   - *Custom firmware:* build a small native ARMv5 binary (timecode source/sink or MIDI
     bridge) that uses the Gemini's own jacks via ALSA, and flash it in place of `cdmp_next`.

## Next steps
- Load `artifacts/cdmp_next` into Ghidra (ARMv5TE LE, base from the ELF) and pull the MIDI/HID
  map + the `/dev/wheel` and pitch scaling — gives the controller protocol with no reflash.
- Get the Freescale LTIB i.MX23 toolchain (gcc 4.1.2 / glibc 2.5) and build a "hello" ARMv5TE
  softfp binary; prove it runs by swapping it into the rootfs and repacking.
- Write the SB v2 *repacker* (inverse of `sbv2_unpack.py`: lay out header + section + zero-key
  CBC-MAC/SHA-1, encrypt section with a fresh DEK). The build side is already spelled out in
  Rockbox `sb.c::sb_write_file`.
- Before any flash: confirm a UART console + recovery path (i.MX23 USB recovery / `kobs-ng`),
  so a bad image is always recoverable.

## Files
- `setup-re.sh` — rebuild the whole toolchain (radare2, binwalk, unblob, Ghidra, multiarch binutils).
- `triage.sh` — one-shot first-pass analysis of any `.gci`/`.sb`.
- `sbv2_unpack.py` — SB v2 decryptor/unpacker (zero-key + fallbacks; SHA-1/CBC-MAC checked).
- `sb_bootstream.py` — parse the boot command stream; dump LOAD payloads + reconstruct RAM image.
- `artifacts/cdmp_next` — the DJ application binary.
- `artifacts/loadmap.txt` — the boot LOAD/CALL/JUMP listing.
- `artifacts/rootfs-manifest.txt` — full file list of the extracted rootfs (391 files).
- `artifacts/dj-binaries.txt` — the Gemini-specific executables.

---

# Addendum 90 — test player 6g (development)

Sander's decisions behind it: DECISIONS W60 (2026-12-10 23:00 UTC, "Lets go": test player 6g, the CDJ's pause and his six remaining items of
Q199/Q200), Q226 (the CDJ's audible pause, after A60, tried on the unit first), Q241 (hard joins, like the CDJ), Q243 (173 ms, 13 CD frames, like the
CDJ), Q244 (both stopped states copied; silence where the CDJ plays leftover audio before a track's start), Q245 (in CDJ mode the paused jog and
SEARCH move the pause point and the stutter follows; VINYL mode as today), W59 (his principle: our player copies the CDJ's behaviour), Q199's
second, third and fourth items and Q200's second, third and fourth (HANDOVER §9 item 15 gives each one's record). The spec of the pause is the
CDJ-2000NXS2's own rule, measured on its firmware in the emulator and confirmed in its code (`work/cdj_pause/REPORT.md`'s rule table and
`CODE_CHECK.md`, outside the tree: their numbers only here). Built on a copy of main at d3ad352 (release A60 and the room change, Addendum 89) in
`work/tp6g/mdj`; the untouched copy is `work/tp6g/base`; the patch `work/tp6g/patches/O.patch` (`diff -ruN base mdj`). A development player: not
cleared, nothing here has run on a unit, and nothing Sander flashes changes (no boot-path file, builder, packer, `player/onbox/*` or
`atomics*.c` touched; no pin moved). Line numbers as built on 2026-12-11.

## 1. The CDJ's audible pause (Q226, Q241, Q243, Q244, Q245, W59)
What the deck does in CDJ jog mode (`player/src/mdj_deck.h`; VINYL mode keeps its silent pause and its frame search, unchanged):
- **Two stopped states, as the CDJ's MAIN has them** (CODE_CHECK.md §3): *paused* (`stut`, l.194) stutters; *standing on a cue point* is silent.
  PAUSE (`mdj_play_pause`, l.391), a SEARCH tap (l.292) or a jog turn (l.753) on a paused deck make it paused; CUE in pause (it sets the cue),
  a back cue, the end of a CUE preview (`mdj_stut_cue`, l.281, called at l.405 and l.415) and a load (a fresh deck) leave it standing on the cue,
  silent (since the fix round, §11: a flag of its own, `stut_cue`; a SEARCH tap there starts the loop with P unchanged, the jog there is ignored).
  A deck stopped by the track's end is not paused (silent). `mdj_stut_sounds` (l.247): paused, CDJ mode, not playing, no SEARCH scan
  (the scan sounds instead), no VINYL frame search left running, no SLIP PAUSE.
- **PAUSE while playing**: the cut at the playhead, P = the clock's position (with MASTER TEMPO or a key shift the clock first lands on the frame
  being heard, `mdj_stretch_land`, so the cut is where the listener is: l.389); 908 output frames of digital zero (`MDJ_STUT_GAP`, l.72: the
  CDJ's mean, its 1176 less its cut's mean 268 past the point; `mdj_stut_pre`, l.883); then the loop (`mdj_stut_loop`, l.898): the track's
  [P - 13 CD frames, P) (`MDJ_STUT_CDFR`, 13/75 s of the track: 7644 frames at 44.1 kHz, 8320 at 48, CODE_CHECK.md §1), pass after pass back to
  back, the seam a hard cut (Q241) at unity gain, for as long as the deck stays paused, through the same rate path as playback: the clock's
  interpolation at the tempo's rate (its speed and pitch; the overshoot past P carried into the next pass, so a pass takes 7644 / s output frames
  as the CDJ's does), and with MASTER TEMPO or a key shift through the stretcher (the pitch kept; the stretcher then runs while the deck is paused,
  `kl_stut`, l.956, l.978; its stutter no track's look-ahead, l.843). The slice's part before the track's start is zero (Q244, l.908). It reads
  through a copy of the clock (the deck's stands at P), from the decoded window only where the ring holds the frames (`mdj_pcm_holds`,
  `mdj_pcm.h` l.425, `mdj_engine.h` l.149): a slice not decoded yet (a far jump and a pause at once) is zero, counted in `stut_miss`, and nothing
  is asked of the decoder (no re-centre, no underrun); the window keeps 20 s behind the paused playhead (10 s at 96 kHz, 5 s at 192), far more than
  the slice.
- **PLAY while looping**: the loop cut, 12 frames of zero (`MDJ_STUT_PLAYZ`, l.394), then the track from P (with the stretcher in, it starts
  afresh at P: PLAY on time, as Q140 has it, l.946).
- **P moved while paused** (Q245): a SEARCH tap moves P one step of 1/150 s of the track (`mdj_stut_move`, l.276; the step Q118 set), the jog
  moves it in whole such steps at the frame search's scale (1.8 s a platter turn; the remainder of the counts kept, `stut_acc`; REV the other way,
  as the frame search's); the running pass plays on to the new P, or ends at once when P moved behind its read head, and the next pass starts at
  the new P less 13 frames (l.906), as the CDJ's jog trace shows (`work/cdj_pause/runs/pa/seg_jog_detail.txt`: passes of 18 and 17 frames while P
  moved on, of 12.5-11.5 while it moved back). No scrub, no fade: this replaces Addendum 75's frame-search sound and Q118's in CDJ mode. From the
  cue point a tap or a turn of a step starts the loop at once (since the fix round, §11 items 1-3: from the cue point a tap starts it with P
  unchanged and a turn does nothing; a fast jog forward's read point jumps 40 half-frame blocks when about 60 behind). A SEARCH held 300 ms scans at
  4x as before (the stutter yields), and the stutter
  starts afresh at the scan's end; a relocation (a beat jump, CALL) starts the next pass at once at the new P (`stut_gen`).
- **CUE in pause and a back cue** (and the end of a CUE preview): the deck's last output frame held and faded over 16 frames by 1 - (3t^2 -
  2t^3), t = k/16, k = 1..15 (32768 - 384k^2 + 16k^3 in Q15, exactly), then silence (`mdj_stut_pre`); CUE held in pause previews from the cue
  after the fade, as before (since the fix round, §11 item 4, DECISIONS Q248: CUE while paused sets the cue and stands silent, held or not; CUE
  held on the cue point previews from it).
- **VINYL while looping** cuts to zero (the stretcher's stutter dropped: l.946); **back to CDJ mode while paused** the 908 frames of zero, then
  the loop afresh (`mdj_vinyl_set`, l.658; since the fix round 1300 frames, 29.5 ms: §11 item 5).
- **The real-time rules** (SAFETY D5): the loop is integer arithmetic on a copy of the clock on the audio thread's stack, `memset` and the
  clock's own render; no allocation, no lock, no print, no system call. `lockalloc_test --sim` on `sim_pause.txt` counts no allocator call and no
  print under the deck lock (verify.sh).
- Changed with it, by Q245 and the CDJ's PLAY: `transport_test` [5]'s CDJ-mode PLAYs and `transport_check.py`'s two land 12 frames short (PLAY's
  zero); `mdj900_check.py`'s SEARCH taps on the paused deck (CDJ mode there) move it at the tap itself; `transport_test` [4]'s CDJ-mode jog line
  says whole steps; the sim's self-check leaves PLAY's zero and the CUE fade out of its comparison (`mdj_player.c` l.2253, as a ramp's gain).
  `mdj_deck_still` (l.252) counts a sounding stutter as rendering (the panel's refresh is not measured meanwhile: Q202).
- **Where it goes beyond or differs from the CDJ's measured rule, chosen here and to be confirmed by ear** (W37: none of them overrides a
  recorded decision):
  - back to CDJ mode while paused: the 908 frames of zero, then the loop; the CDJ gives a 6 ms blip, then 18.5 ms of zero (REPORT.md's table):
    the blip not copied (the brief: "the same short silence"); since the fix round the blip's and the zero's 29.5 ms as silence (§11 item 5);
  - the jog's scale: the frame search's, 1.8 s of the track a platter turn, in whole half-frame steps (the brief's); the CDJ moved P 19 steps
    for 240 counts (about 12 counts a step; its counts a turn not measured);
  - a jog turn on the cue point: the CDJ was not seen to react to one small turn (CODE_CHECK.md §3, one speed tried); here a turn of a step
    moves P and starts the loop, as a SEARCH tap does (the brief's choice); since the fix round ignored, as the CDJ (§11 item 2, DECISIONS Q249);
  - a SEARCH tap on the cue point: REPORT.md's table says the loop starts with P unchanged; here the tap also moves P one step, as Q118 has every
    paused tap do (the brief's "moves the point"); since the fix round P unchanged, as the CDJ (§11 item 1);
  - the end of a CUE preview fades as a back cue does (the CDJ's cue state entered from play: inferred from CODE_CHECK.md §3, not measured; since
    measured, MORE.md §3: the same fade);
  - CALL on a paused deck keeps the stutter at the called point (our CALL does not set the cue point, the CDJ's does and stands silent there);
    a beat jump while paused restarts the pass at the new point; a hot cue plays at once; REV on a paused deck keeps the slice forwards (the
    DSP's "block minus 26"); the track's end silent; PITCH BEND and the nudge not in the loop's rate; a tempo under 1/64 silent;
  - with `audio_rewind` on (off by default) a back cue's fade starts from the last frame rendered, which the rewind may have given back;
  - Q140 (2026-11-22: keylock stops working once paused, PLAY on time): PLAY on time is kept (the stretcher afresh at P); while the stutter
    sounds with MASTER TEMPO or a key shift the stretcher works as in play (its cost as playing's: below), as the CDJ's stutter goes through
    its stretcher (REPORT.md's table) — Q140's "no processor work while paused" gives way there to Q226 and W59; a silent pause (VINYL, a
    cue point) idles it as Q140 has it. Put to Sander (W37): his Q246, 2026-12-11 07:37 UTC, "Yes, like the CDJ" (changes Q140 for the stutter
    only).
- **Tests**: `tests/pause_test.c` (new, 46 checks, its 13 sections on a ramp that names its frames and on WAVs it writes; host, ASan+UBSan with
  leak checks, 32-bit and ARMv5 under qemu, the same output), `tests/pause_check.py` with `tests/testdata/sim_pause.txt` (new: through the
  player, `--unit 0x0d`, the panel's VINYL and SEARCH buttons, 12 checks at 44.1 kHz against REPORT.md's numbers and 3 at 48 kHz; the host,
  ASan+UBSan, 32-bit and ARMv5 players, their audio identical). Measured: PAUSE gives exactly 908 frames of zero and then 20 passes of [P - 7644,
  P) bit for bit; PLAY 12 frames of zero and then P; the fade's 15 values to the integer; at +8.9 % and -8.9 % a pass every 7019.24 and 8390.86
  output frames (7644 / s: 7019.25, 8390.82); at +9 % in the sim 7012.88 (7012.87); MASTER TEMPO at +8.9 %: every frame from the slice, 22 passes, one every 7021.1
  output frames (7019.25 within 3 %: the stretcher's segments, not sample-exact, as the CDJ's DSP is not either), the source read at 1.0
  inside its segments in 92 % of frames (the pitch kept); a 48 kHz track 8320 source frames every 7644 output frames; the window
  at 44.1, 48, 96 and 192 kHz keeps the slice behind the paused playhead with its oldest frames given up, nothing missed, the output bit for bit the
  same deck's on the whole track in RAM; a far jump and a pause at once: 1140 frames of the slice zero, no underrun, no seek asked, then whole.
- **Each part fails without it** (mutants on copies, `work/tp6g/scratch/mut/mut.py`, host builds): the stutter off (25 of pause_test's checks and
  9 of the sim's 12 fail); no zero before the loop (7; 3); one CD frame instead of 13 (Q226's first figure: 15; 6); no PLAY zero (1; 2); no fade
  (4; 3); the seam's overshoot dropped (2: the period 7020.00 against 7019.25); a pass not ended when P moved behind it (1); the window not
  consulted (4: underruns and seeks at the far jump); the stretcher left to idle (2); the jog back to the frame search's scrub (6; 4); SEARCH back to
  it (3; 2); the part before the start not zero (1); MASTER TEMPO's cut not landed (1); VINYL off without the zero (1; 1); CUE leaving the deck
  paused (2).
- **Cost** (`player/bench/cpu_bench.c keylock_deck`, its new event 7, exact ARM926 instruction counts under qemu, 256-frame periods, `verify.sh`
  pins the bounds): paused in CDJ mode at +6 % 98,919 instructions a period (17.0 M a second) against 98,106 playing there; with MASTER TEMPO
  226,277 (39.0 M a second) against 226,067 playing; at 0 % 1,791 a period (0.31 M a second, the copy path) against 977 playing; VINYL's silent
  pause 1,191 (and 1,657 with MASTER TEMPO). The stutter costs what playback costs at the same settings, within 1 %; its largest period 99,442
  and 255,508 (playing with MASTER TEMPO: 269,670). Memory: the deck 48 B larger (38,408 B on the ARM926), no buffer; the window as before.
  (Corrected in the fix round, the check's L7: with §2 and §3 also the 1 ms reader's `mdj_rd_t` 776 B larger, 6,392 to 7,168 B, and the 8 KB static
  print buffer with its 8 KB copy on the stack of `app_mx_unlock_say`; §11.)

## 2. The main loop's lines under the deck lock (Q199's second item)
Release A59 handed the audio thread's lines to the main loop (`mdj_aulog.h`, Addendum 82 §3); the main loop still printed with the deck lock
held (a toast, a sync or Pro DJ Link role change, MASTER TEMPO, the hot cue bank, the knob's times: Addendum 82 §23), and musl's stdio lock has no
priority inheritance, so the audio thread could wait on whoever printed. Now `player/src/mdj_player.c` l.112-146: every `pthread_mutex_lock`,
`_trylock` and `_unlock` of the file (all on the deck lock) goes through `app_mx_lock`, `app_mx_trylock` and `app_mx_unlock`, which keep the
holder, and every `fprintf` through `app_fprintf`: a line to stderr made by the thread that holds the deck lock goes into an 8 KB buffer
(`vsnprintf`: no lock, no allocation, no system call), copied while the lock is still held (`app_mx_unlock_say`, l.124: the next holder cannot
overwrite it) and written with one `fwrite` once it is let go, in order; a full buffer counts the lines it dropped and says so; any other line as
before; a crash writes what is still buffered with `write(2)`, as the audio thread's ring (`app_au_crash`). The source's own spellings stay (the legs that read them
are unchanged). The audio thread prints nothing under the lock (its unlock writes nothing); the 1 ms reader takes the lock through its own
trylock and prints nothing under it on the unit (`verify.sh` l.633, "the 1 ms reader allocates nothing, prints nothing and never waits for
the deck lock on the unit"; a lexical leg, no callee read: since the fix round the reader never prints, counted at run time, §11 item 8). **Test**: `tests/lockalloc_test.c` hooks every stdio output call of the player's
sources (fprintf, vfprintf, fwrite, fputs, fputc, putc, puts, printf, perror) and counts the ones made with the deck lock held: [0] its own print
under the lock counted; [7] MASTER TEMPO on, the hot cue bank flipped, TEMPO RANGE's toast and MASTER TEMPO off, each acted on with the lock held:
their lines out in order, none printed with the lock held, none written from the shared buffer (a copy); [1]-[6] none; every `--sim` session none (the two synthetic ones, the three real ones
of `verify.sh` §6, and `sim_pause.txt`). 16 checks (12 before); host, ASan+UBSan, 32-bit, ARMv5. **Fails without it**: with `app_fprintf`
printing at once, [7] counts 5 prints under the lock and [1]-[6] 4 (2 of the 16 checks fail); with the shared buffer written after the
unlock instead of the copy, [7]'s second check (5 writes from it).

## 3. The nudge gap (Q199's third item)
While a key waited for the main loop the 1 ms reader summed the nudge's reads into one (6b's check, its low 1): fed at the first open read, the
sum spanned the nudge's fixed 60 ms blocks, the block it closed counted none of it, and level A's bend dropped for up to a block after the wait.
Now `player/src/mdj_reader.h` l.75, l.93, l.174-191: the reads that wait are kept one by one (each that carried a count with its own time and the
time of the reads without one before it; 32 of them, more summed into the last as before), and fed in order at the first open read
(`mdj_rd_nudge` returns 2, `mdj_rd_nudge_next`; the player's two feeds, `mdj_player.c` l.1935, l.1949): the nudge sees them as they came. An open
read with nothing waiting is fed as before, so the nudge Sander chose blind (Q174) is the same read for read; `mdj_nudge_read` is unchanged.
**Test**: `tests/reader_test.c` [14] (3 checks): a push at 180 degrees a second, waits of 70, 93 and 35 ms at three phases of the blocks: in the
100 ms after each the deck's nudge is the same as without the wait at every read and never 0 (6b's summed feed, run beside it: 0 at 49 and 19 of
those reads). [4]'s feed check now drains the reads one by one. 53 checks (49 before), 48 under `--no-timing` (44; with §7's). **Fails without it**:
with 6b's summed feed back (each reader its own sum), all three of [14] fail: the nudge differs from the one without the wait, and drops to 0
at 49 and 19 of the reads after the 70 and 93 ms waits.

## 4. PLAY with SYNC onto a loop just re-looped or called (Q199's fourth item)
RELOOP and a memory loop's CALL leave a paused deck on the loop's in-point; PLAY with SYNC then moves the playhead into phase (`app_sync_align`,
up to half a beat), and moved before the in-point the render pulled it onto the in-point, out of phase by the move (test player 4's check, its
low 2; TRANSPORT-3 outside Q111's fix 8). Now `mdj_deck_seek_in_phase` (`mdj_deck.h` l.352) arms the loop's wait (`mdj_loop_arm`, AUTO LOOP's
since Addendum 75) when the in-phase seek lands before an active loop's in-point by a beat at most: the playhead plays into the loop in phase.
**Test**: `tests/transport_test.c` [8] (8 checks, after a line of its own): RELOOP, PLAY, PLAY in phase 0.3 beat before the in-point: a period
later moved by exactly the frames played, into the loop at beat 9 in phase and round it; a memory loop's CALL the same (0.4 beat); moved into the
loop: inside as before; 1.5 beats before: the render's rule as before. **Fails without it**: 6 of the 8.

## 5. REV with keylock: the position the player sends (Q200's second item)
`mdj_deck_heard_pos` (BEAT SYNC's, the output clock's and Pro DJ Link's) took the stretcher's look-ahead off the clock in both directions; with
REV the clock runs on backwards past the ear, so the heard frame is the clock plus the look-ahead (5.1's check, its low 5: up to 175 ms off). Now
`mdj_deck.h` l.853: with REV, the clock plus the look-ahead, folded into an active loop as `mdj_deck_shown_pos` folds it. **Test**:
`tests/deck_test.c` [24] (6 checks): 2 ms clicks every 0.7 s played backwards with MASTER TEMPO at +6 % (44.1 and 96 kHz) and with KEY SHIFT +3 at
+6 %: each heard where `mdj_deck_heard_pos` said, within 3 ms of the same deck played forwards (+2.4 against +2.1 ms, +2.5 against +2.1, -13.0
against -11.9). **Fails without it**: the three REV checks (+91.9 ms at 44.1 kHz).

## 6. The phantom first beat (Q200's third item)
Before the grid's first beat `mdj_grid_prev_beat` answers 0 once the beat extrapolated there would lie before the track's start, and the beat
walk took frame 0 for a beat at a jump onto it: playing from within 2 ms of the start sent "beat 0" before beat 1 (Addendum 75 §17). Now
`mdj_player.c` l.1002-1035: `app_no_beat0` (frame 0 is a beat only where the grid's first entry lies whole beats from it) in `app_beat_before`
(none: `MDJ_NOCUE`) and in the loop's first beat (both walks). **Test**: `tests/beat0_check.py` and `tests/testdata/sim_beat0.txt` (new, 4
checks: the synthetic track with its grid 200 ms later, PLAY from frame 1, BEAT JUMP back to the start while playing, a 1-beat loop from frame
1: no beat numbered 0 or below, the first beat after each beat 1 at frame 8820, the loop's each beat 1); host, ASan+UBSan, 32-bit, ARMv5.
**Fails without it**: all 4 (the base player sends beats 0, 1, 2, 3, 0, ...).

## 7. The reader's timing: read first (Q200's fourth item)
Q157's guard probed the deck lock first and skipped the period's read while it was held, so a busy stretch's first counts were read, and timed,
only at its end (6a's check, its follow-up's low 3: jog sample to read, a mean 0.96 ms against 0.59 under render-like holds). Now `mdj_reader.h`
l.278: every period reads the device first, then tries the lock; held, the record is kept whole with its read's time for the first period that gets
the lock (the kept path Q157's loop already had), and no other read is made meanwhile. It still never waits for the lock (Q157), makes no system
call under it, and loses nothing a waiting reader would have read. **Test**: `tests/reader_test.c` [11]: holds of 60 ms begun right after a
step: in each of five the reader read the device at its next period, kept that record (none skipped) and stepped it after the hold with its own
time, the read in the reader's first period of the hold, as its own clock readings count them (in every build, the ARMv5 one under qemu too: a
count of what the code decides, not a timed gap, HANDOVER §10; since the fix round each hold begun with the reader parked after its step,
whenever the test's thread is woken: §11 item 10; the read's time printed, 992 us after the hold began at most in a run here).
**Fails without it**: with the probe first back, [11]'s first two checks (no read in such a hold); a reader that reads a period late in a hold
(a mutant of its own) fails the count alone (its read the second period, 2.0 ms after the hold began: a timed bound of 3 ms would have passed
it).

## 8. The room, by building
Built on 2026-12-11 in the build container (`release/build_images.sh` into scratch, outside the tree, then the player test image as
`verify.sh` §3 builds it: `work/tp6g/scratch/room/measure.txt`): exit 3, as expected (the add-on's player changed); the v2 image byte-identical to
its pin (e4af1e2f...); the player built twice, identical. **The add-on: 7,283,504 B, 59,342 B of room** (62,650 B before: the change costs
3,308 B), still the binding limit; **the player test image: 7,279,201 B, 63,645 B of room** (67,105 B before: 3,460 B). The add-on built here
(not pinned, not cleared, never to be flashed): sha256 486a98f2...; the player test image 44e10a84...; the ARMv5 player e981d96d.... The images
were deleted once measured.

## 9. The gate
In the build container (the gate container; the gate VM's run comes later): a fresh copy of the tree (`cp -a`, `work/tp6g/scratch/vt3/tree`) and,
outside it, `verify_trim.sh`, the tree's `verify.sh` less §4 alone (the logger's test needs mknod, which the container refuses; `mk_trim.sh`
checks that nothing else differs), run by `run_trim.sh` as root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, a 7 GB tmpfs work directory:
**2026-12-11 01:16:07-02:10:39 UTC, 460 PASS, 21 FAIL, 0 skip** (exit 21). The 21: test player 6d's 19 container failures, by name (their
first 120 characters identical to `work/tp6d/scratch/vt/vt.log`'s: `ledproto_test` in its four builds (mknod), TSan's six (this host's kernel
and TSan's memory map), `tools/mdj_net.py` end to end (dmesg), the boot emulator under ash and under dash and the boot soak (mknod of block
nodes), `stick_test` and the ARMv5 `hatch_test`/`stick_test` (the same), the unreadable pair file (the tmpfs's `lseek` on a directory), the
two locked-RAM legs (`ulimit -l`)); imgverify's "unpacked tree vs cpio read" on each of the four images, the stock one too (the container's
unpack drops the setuid bits of `bin/busybox` and `sbin/mount.nfs`: Addendum 89 §7; its output kept, `work/tp6g/scratch/vt3/imgverify.txt`,
every other check of it passing, its carve giving the room of §8 to the byte); and the add-on pin leg (`... BYTE-IDENTICAL to the recorded
mdj_addon.gci`): a development player's add-on is not the released one — the add-on §3 built is 486a98f2..., the player test image
44e10a84..., the v2 image e4af1e2f... (its pin), the same three `build_images.sh` built for §8: reproducible. Passing among the rest: the
brick audit and its selftest's plants, the device guard's tests, the syscall table and its selftest and the ARMv5 syscall audit,
`lockalloc_test` in its four builds and every sim session through it, `noinline_check`, the reader's and the audio thread's lexical legs,
the 13 legs of this addendum, the pins changed here and the docs legs; the copy left as found (§10's own legs). After it `diff -rq` of the
copy against the tree: only `docs/FINDINGS.md` (this section, written after the run). An earlier run (2026-12-11 00:20:28-01:15:19 UTC, on
the tree before §2's copy under the lock, §7's count and their pins) gave 460 PASS and the same 21. `release/check_pins.py`: PINS
CONSISTENT; `player/tests/libscan.py`: LIBSCAN CLEAN.

## 10. Not verified
- Anything on a unit: the stutter's sound on the MDJ's DAC, its clicks at the seams on real music, and how the jog and SEARCH feel paused; the
  choices of §1 not measured on the CDJ (an ear check on a real CDJ-2000NXS2 would settle them); 48 kHz on a real CDJ (the code's and the
  emulator's answer is 8320 frames).
- The full `verify.sh` with §4 and the legs the container cannot run: the gate VM's development run, its copy pinned to the add-on it builds
  (`V3_SHA`, as for every test player: a development player's add-on is not the released one, so that leg fails on an unpinned copy).
- The independent check and a review (the gate's checkers changed: `verify.sh`'s new legs and pins, `lockalloc_test.c`, `reader_test.c`,
  `transport_check.py`, `mdj900_check.py`). (The independent check came on 2026-12-11, `work/tp6g/patches/CHECK_6G.md`; its findings and the
  CDJ measured again led to the fix round, §11, which has its own list of what is not verified.)

## 11. The fix round: the independent check's findings and the CDJ's states measured again (2026-12-11)
Built on a copy of 6g as built (`work/tp6g/fix/mdj`; 6g as built is `work/tp6g/snap_built`): its patch against 6g `work/tp6g/patches/O2_fixes.patch`,
against main (d3ad352) `work/tp6g/patches/O2.patch`. What led to it: the independent check of 6g (`work/tp6g/patches/CHECK_6G.md`: 0 high, 2 medium,
8 low), the CDJ-2000NXS2's own program measured again in its emulator (`work/cdj_pause/MORE.md`, 2026-12-11: the jog on a cue point, a fast jog in
pause, CUE held, the blip) and its manual's steps for adjusting the cue (`work/cdj_pause/MANUAL.md`), all outside the tree, and Sander's decisions
of that morning: Q246 (MASTER TEMPO during the stutter: "Yes, like the CDJ"), Q247 and Q249 (the jog on a cue point: "Nothing, like the CDJ", after
the manual's check), Q248 (CUE in pause away from the cue: "Copy the CDJ"), under his principle W59 (our player copies the CDJ's behaviour). Nothing
here overrides a recorded decision (W37): Q249 narrows Q111's "jog cueing while paused" on a cue point, as its question said; Q248 changes CUE in pause
in CDJ mode, as its question said. A development player: not cleared; no boot-path file, builder, packer, `player/onbox/*`, `atomics*.c` or
`firmware/*` changed, no pin moved. Each test was run as `verify.sh` runs it (host, ASan+UBSan, 32-bit, ARMv5 under qemu) and fails without its change
(the mutants: `work/tp6g/fix/scratch/mut/`, run on copies of the final code). Line numbers are the fix round's, as built on 2026-12-11 (§1-§10 keep 6g's).

**1. A SEARCH tap on a cue point starts the stutter with P unchanged (the check's M1; REPORT.md's "SEARCH tap while at a cue: the loop starts (P
unchanged)", CODE_CHECK.md §3, the manual's step 1).** The deck keeps the CDJ's other stopped state as a flag of its own, `stut_cue` (`mdj_deck.h`
l.214): standing on a cue point — after CUE in pause, a back cue, a CUE preview's end (`mdj_stut_cue`, l.293) and a load (`mdj_deck_init`, l.221) —
never set together with `stut` (paused), cleared by PAUSE, a SEARCH tap, PLAY and a render that plays (l.946). The track's end is neither, as before
(a tap or a turn there moves P and stutters, as in 6g). In CDJ mode a SEARCH tap on a cue point (`mdj_search`, l.304) pauses the deck there — the loop
at once from P less the slice — with P unchanged; only a tap while already paused moves P (294 frames at 44.1 kHz, 1/150 s of the track). VINYL mode
as before (its frame search's step). **Test**: `pause_test` [3] (the tap after CUE in pause: P unchanged, two whole passes of [P - 7644, P) at once)
and [6] (after a back cue), `pause_check.py` on `sim_pause.txt` (the taps at 7400 and 17000 ms: P unchanged, the loop at once), `mdj900_check.py`
(the MDJ-900 session's tap after a back cue now leaves P on the cue, frame 1 there; the tap back after it is clamped at the track's first frame, the
held press forward steps on and scans; since §12, L3, the tap back comes after the held press and must step back 294 frames). **Fails without it**
(the tap moving P again, a mutant): `pause_test` 7 checks ([3]'s and [6]'s taps, P a half frame on, and [3]'s CUE checks after it, which now find
P off the cue), `pause_check.py` 2 (P + 294).

**2. The jog on a cue point is ignored (the check's M2; DECISIONS Q249; MORE.md §1: 31 tries, any size, speed and way, touched or not).** In CDJ mode
the paused branch of `mdj_jog` (l.772) takes no count while `stut_cue` is set: silent, neither P nor the cue moves, nothing kept for later
(`stut_acc` starts at 0 at the tap). After a SEARCH tap there (now paused) the jog moves P as in pause. VINYL mode unchanged. **Test**: `pause_test`
[6]: on a cue point after a load, after CUE in pause, after a back cue and at a CUE preview's end, seven turns each (13 counts; 384 back; 1920 in 1 s;
3840 back in 0.75 s; 3840 in 0.3 s; 11520 back in 1 s; 3840 back in 0.3 s with the top touched): every frame zero, P and the cue unchanged, standing
on it; then a SEARCH tap, and a tenth of a turn moves P 27 steps; `pause_check.py` (a JOG of 384 counts and a PUSH of a turn in 0.2 s through the
1 ms reader on the cue point: silent, P unchanged); `transport_test` [4] (CDJ mode on a fresh deck's cue point: the turn ignored; after a SEARCH tap
the same place as VINYL's). **Fails without it** (the turn taken on a cue point again, a mutant): `pause_test` 6 checks ([6]'s four cue-point
checks and the two after them), `transport_test` [4] 2, `pause_check.py` 4 (the cue-point check and the three after it: 6g's turns there moved P
and started the loop).

**3. A fast jog while paused (the check's L1; MORE.md §2; Q245 "copy the CDJ").** The stutter's read point plays the track forwards at normal speed
through the same rate path as before, in blocks of 1/150 s of the track (B: 294 frames at 44.1 kHz, 320 at 48: half a CD frame, P's own steps), hard
joins, unity gain: in `mdj_stut_loop` (l.921-942), at a block's first frame, when the read point is MDJ_STUT_FAR (60) blocks or more behind P (P run
ahead faster than 1x), it jumps MDJ_STUT_JUMP (40) blocks on, its phase within the block kept (l.931); while it is that far behind each chunk ends at
the next block's start, where the jump is judged, and nearer it runs to P, as before (l.933: P moves only between renders, so no block can begin that
far behind once a chunk begins nearer; the steady stutter's chunks are 6g's, and the block's size shares the slice's one division); when it
reaches P it starts a new pass 26 blocks (13 CD frames) before P, as before; when the jog stops it plays on to P (at most about 60
blocks, 0.4 s of the track) and loops. Backward and slow-forward jogs never lag that far, so they behave as before (passes from the moving P less
the slice), as the CDJ's do. **The 60-block threshold is approximate**: MORE.md estimated the lag at a jump from one run (62 and 59 blocks, +-5;
medium certainty); the 40-block jump was exact in all 36 jumps measured. **Test**: `pause_test` [14]: a turn in 0.2 s and five turns in 1 s (9x),
the output read back frame by frame (the ramp names each): P where the counts put it (+79,380 and +396,900 frames: 270 and 1350 steps), every frame
a copy of the track's at normal speed, no seam but +1, a jump of 40 blocks (+11,761) — each at a block's start 60 to 67 (74) blocks behind P, no
block begun 60 or more behind P without one, 5 (29) jumps (the CDJ: 4 and 29) — or a new pass from P less the slice; the jog stopped, P reached
within 289 (288) ms (the CDJ: 333 and 247) and whole passes after; half a turn in 2 s (0.45x) and a turn back in 0.2 s: no jump, every pass from
the moving P less the slice; a 48 kHz track, two thirds of a turn in 0.13 s: P 175 steps of 320 source frames on, 3 jumps of 12,800 source
frames (40 blocks of 320) at block starts 62-67 blocks of 320 behind P, P reached 259 ms after the jog, then a pass every 7644 output frames
(8320 source frames; read back through the sinc, within 40 frames on this ramp); `pause_check.py`: a PUSH of a turn in 0.2 s through the 1 ms
reader while looping (P 270 steps on, 5 jumps, P reached 311 ms after the push, then whole passes). **Fails without it** (mutants): with no jump, `pause_test` [14]'s two fast checks and the 48 kHz one (6g
played the whole way at 1x: one turn in 0.2 s left 1.75 s of the track to play) and `pause_check.py`'s PUSH check; with the jump taken at any frame
60 blocks behind instead of a block's start, the same three of `pause_test`; with every chunk run to P (the jump judged only where a render happens
to begin at a block's start: 2 and 3 jumps), the same three; with 294-frame blocks at every rate, the 48 kHz check.

**4. CUE in pause (DECISIONS Q248; MORE.md §3; the check's L2).** `mdj_cue_press` (l.418-431) decides by the CDJ's state, as its program does:
paused (in CDJ mode, the stutter running, wherever P is), CUE sets the cue at P (QUANTIZE's snap as before), the last output frame held and faded
over 16 frames, and the deck stands on the cue point, silent — held or not, no preview on that press, nothing at its release; standing on the cue
point, CUE plays from the cue at once (a hard start: no zero, no fade first) for as long as it is held, its release the same 16-frame fade, silence,
back on the cue; PLAY during the hold plays on (as before). On its cue point the cue is taken as it is (the CDJ's cue state sets nothing); standing
anywhere else (after CALL, a beat jump, the track's end: our CALL does not move the cue, the CDJ's does) the cue is set there, snapped, and
previewed, as before. VINYL mode as before (the cue set and previewed while held), not measured on the CDJ. **The measurement covered P away from the
cue** (MORE.md §3, H4, H5); paused with P on the cue point (after a SEARCH tap there) the same state rule applies: the fade, the cue set at P,
silence, no preview. **Test**: `pause_test` [3] (CUE held 2 s while looping: the fade to the integer, then silence all the while, the cue at P, no
preview; its release: nothing; CUE while looping with P on the cue: the same; CUE held on the cue point: the preview from it bit for bit from its
first frame; its release faded; PLAY during the hold plays on), `pause_check.py` (CUE in pause held 200 ms: faded, silent, the cue at P; let go:
nothing; CUE held on the cue point: the preview at once; its release faded). **Fails without it** (CUE
previewing a paused deck again, a mutant): `pause_test` 3 ([3]'s first two and the one with P on the cue), `pause_check.py` 2 (6g previewed from
the cue while CUE was held).

**5. The blip, VINYL back to CDJ mode while paused (MORE.md §4; the check's L3; Q244's principle, silence for leftovers).** The CDJ gives 264
samples of a leftover block (a low bump, then 3 ms of the track), 1036 of zero, then the loop from its start; the player gives MDJ_STUT_VGAP, 1300
output frames of zero (29.5 ms at the DAC's 44.1 kHz, whatever the track's rate), then the loop from its start (`mdj_vinyl_set`, l.676). **Test**:
`pause_test` [7] (1300 frames of zero, then two whole passes from P less the slice), `pause_check.py` (CDJ mode again while paused: 1300 frames of
zero, then the loop). **Fails without it** (908 frames again, a
mutant): `pause_test` 2 ([7]'s two VINYL-off checks), `pause_check.py` 1.

**6. The end of a CUE preview (the check's L4)**: unchanged; MORE.md §3 has measured it now (H0-H3: the same 16-sample fade at the release, then
silence on the cue), which is what 6g did.

**7. Each untested branch a test (the check's L5).** (a) The crash handler's write of the lines said under the deck lock (`mdj_player.c`'s
`app_au_crash`): `aulog_test` [4], a child with the player's crash handler, three lines in the audio thread's ring and a line said under the deck
lock (the player's `app_mx_lock` and `app_fprintf`: buffered, the lock still held), dies of SIGSEGV with the mute, the three lines, then that line on
its stderr (22 checks, 21 before; 23 with item 11's); without the write (a mutant) the line is lost and that check fails. (b) The REV loop fold in `mdj_deck_heard_pos`: `deck_test` [24], a 1 s loop
played backwards with MASTER TEMPO at +6 %: the heard position inside the loop at each of 4135 periods of 64 frames (in 181 of them the clock has
wrapped to the out-point before the ear: folded), a click 3 ms after the in-point heard on each of 6 passes within 3.1 ms of where it said (7 checks,
6 before); without the fold (a mutant) 181 periods lie outside the loop and the clicks are heard 999.8 ms from where it said. (c) The loop's first beat in `app_pl_after` (the walk that
judges a pending beat): `sim_beat0.txt` gains a JITTER of 6.5 ms on the last pass before the 1-beat loop's first beat (due at 3,334,437 us, the
pass 2.4 ms before it): the walk finds the beat after it, the loop's first again (frame 8820 at the next wrap), and `app_pl_after` must find the
same, not frame 0, for the pending beat to be judged — it is dropped as superseded (6.3 ms past it), not sent; `beat0_check.py` 5 checks (4 before);
without `app_no_beat0` there (a mutant) the pending beat is not judged and goes out at its time, 6.3 ms behind the clock's latest estimate (the
rule drops a beat moved more than 5 ms), and the check fails. (d) A VINYL SEARCH tap pausing the deck the CDJ's way (`mdj_search`,
l.308): `pause_test` [7], a VINYL deck on its cue point, a SEARCH tap (the frame search's step), then VINYL off: 1300 frames of zero and the loop at
the step's P; without it (a mutant) the deck stays silent and that check fails. The `!scan` in `mdj_stut_sounds`, which the check found nearly without effect, is kept (it keeps a
scan's frames out of the stutter's state and costs nothing).

**8. The 1 ms reader never prints (the check's L6).** The reader (SCHED_FIFO 40) takes the deck lock with its own trylock (`mdj_reader.h`,
included before `mdj_player.c`'s wrappers), so a print reached from its step went to stderr at once, under the lock, from a real-time thread, and
only `verify.sh`'s lexical leg (l.633: bodies and cases, no callee) stood against it. Now the reader names its thread (`app_reader`, l.2071: a plain
store, no system call), and `app_fprintf` (l.137-139) does not print a line said on it: it counts it (`g_rdt_unsaid`, one writer, no stdio, no
system call on that thread) and the main loop says how many, once a pass (`app_rd_say`, l.2079, beside `app_au_take`). Nothing is printed there
today (the check's call graph: none reachable), so the count stays 0 and nothing is lost. **Test**: `rdmain_test` [7] (21 checks, 18 before), with
every stdio output call of the player's sources and headers hooked before the first of them is included (fprintf, vfprintf, printf, fwrite, fputs,
fputc, putc, putchar, puts, perror, fflush): over [3]-[5] (the real reader thread beside the device main loop's functions and a feeder: its step,
the deck-only keys it acted on, 25 of the 38 in a run, and their callees) no stdio call on the reader's thread, with the lock or without it, and
none said there through the player's fprintf; a line said on the real reader's thread (act_key's hook, HOT CUE 1 acted on in the reader) not
printed, no stdio call there, counted, said once by the main loop's `app_rd_say`; and every one of the 38 deck-only keys acted on as the reader acts
on one (act_key under the lock, its context set) on a thread named as the reader, down and up, unshifted and with SHIFT, from four states of the
deck (playing in CDJ mode, paused the CDJ's way, on its cue point, VINYL with SLIP on and a loop): 304 actions, no stdio call there, and no
allocator call either (the count of [6]). Host,
ASan+UBSan, TSan, 32-bit, ARMv5. **Fails without it** (mutants): without the guard the second check (the line printed on the reader's thread: a
stdio call there); an `fputs` added to a deck-only key's path (in `mdj_hot_press`, `mdj_deck.h`, included before the player's wrappers) all three
(118 and 115 stdio calls on the reader's thread over [3]-[5] in two runs: the feeder's timing varies); an fprintf added to act_key's LOOP 1/2 case all three too (counted by the guard, not printed:
the first finds lines said on the reader's thread, the second 2 counted where its own 1 was said, the sweep more). SAFETY D5 now says what is checked:
the main loop's lines under the lock by `lockalloc_test`, the reader's thread by `rdmain_test` [7], and what is not covered (a stdio call other
than that fprintf on a path no test drives).

**9. The record (the check's L7).** §1 and HANDOVER §9: Q246 answered (2026-12-11 07:37 UTC, "Yes, like the CDJ": the stutter through the
stretcher with MASTER TEMPO, as built); the memory line in §1 corrected below.

**10. reader_test [11] deterministic (the check's L8).** Its five 60 ms holds were each to begin right after the reader's step, with no record in
hand (`in0 == 0`); the test's thread took the lock back through `pthread_cond_wait`, and when it was held off the CPU long enough the reader's next
period had read already (outside the lock), and the check failed though the reader was right. Now the reader's sleep (its loop's own `cns` hook,
`drv_cns`) parks it after the step the hold waits for, with no record in hand and no lock held, until the test's thread holds the lock; then it
sleeps as asked, and its next period, the hold's first, reads. Nothing is loosened: the same checks, the same bounds, no retry. A stand-in device
whose read takes 1.5 ms (the read before the trylock: the window the race needs, widened) fails 6g's [11] in 5 runs of 5 and passes the new one in
5 of 5 (`work/tp6g/fix/scratch/l8/`); 6g's mutants of the reader still fail it (the probe first: the hold's first two checks, no read in it; a
read a period late: the third, 2 of its periods).

**11. aulog_test [5] lost its line under qemu-arm (the second trimmed run's one new failure, below).** The ARMv5 `aulog_test` (leg 741)
failed [5], "the main loop's own function (app_au_rt_say, called twice on this thread) says it once (0 lines)". Not from this round: 6g as
built fails it too (the coordinating session, outside the tree, `work/tp6g/fix/scratch/au_me`: 4 runs of 8 under qemu-arm; main, A60 with the
room change, 8 of 8 passed); 6g's builder's run and the first trimmed run passed it by chance. The cause, found with a copy that prints the deck
lock's holder record (`work/tp6g/fix/scratch/aul/`: 4 of 8 runs failed): in each failing run, once the audio thread of [2] had ended and nothing
held any lock, the record still said one hold, by the main thread (`g_ml_held` 1, `g_ml_owner` the main thread), so `app_au_rt_say`'s line went
into the buffer of lines said under the deck lock (124 bytes waiting) and was never written. The record is 6g's (§2): `app_mx_lock`,
`app_mx_trylock` and `app_mx_unlock` keep one holder record for the one lock they wrap. In the player every lock they wrap is the deck lock
(`a->mx`: all 71 locks, the one trylock and all 74 unlocks of `mdj_player.c` after the wrappers name it; `mdj_audio.h`, the one header included
after them, takes none), so the deck lock itself orders every change of the record: nothing to change in the player. `aulog_test` includes the player whole, and
its own helpers defined after it (`cap_from`, `find`, `fpcm_fail`: its captured lines' mutex and its stand-in PCM's) took their mutexes through
those wrappers: the main thread's `find` (every 2 ms while it waits for a line) and the audio thread's trylock of the deck lock (every period)
changed the record at once under two different mutexes, and a change was lost (under qemu-arm often: musl's ARMv5 atomics go through the kernel
helper, which qemu runs with the other threads stopped, so both resume together). Before 6g there were no wrappers. **The fix** (the test only):
the three helpers take the test's own mutexes with the real calls, `(pthread_mutex_lock)(...)`, which the player's function-like macros do not
reach; and a new check: once the audio thread has ended, the record clear (no hold, no holder, nothing waiting), so a line the main loop says next
is printed at once (23 checks, 22 before). `rdmain_test` [7]'s one own lock (`g_err_mx`, taken with no other thread running: harmless there) is
taken the same way. (`lockalloc_test`'s `la_preset` takes its own `la_omx` with the plain call: the test undoes the player's lock and hook
macros right after including it, `lockalloc_test.c` l.138-140, so that lock reaches neither the holder record nor the test's own counts; this
paragraph said otherwise until the fresh check of the round, its L2: corrected in §12.) **Test**: `aulog_test` as `verify.sh` builds it: host, ASan+UBSan and 32-bit pass,
23 checks each; ARMv5 under qemu-arm 24 runs of 24 (the fixed copy alone, before, 24 of 24). **Fails without it** (the three helpers through the
wrappers again, as 6g built them: a mutant outside the tree): 7 runs of 12 under qemu-arm, each with the new check (held 1, the holder this
thread) and [5] (0 lines); a lopsided form (the helpers' lock with the real call, their unlock through the wrapper) fails the new check in every
run on all four builds (held about -596), and [4]'s deck-lock line with it.

**The memory, corrected (§1's line, L7)**, on the ARM926 (sizeof, built for it): the deck 38,416 B (base 38,360; 6g 38,408: +48; the fix round's
`stut_cue` +8 with its padding), allocated once a load; the 1 ms reader's `mdj_rd_t` 7,168 B (6,392 before 6g: +776, the nudge's 32 waiting reads,
§3), inside the app; the print buffer of §2, 8 KB static (`g_ml_buf`), and its copy on the stack of `app_mx_unlock_say` (8 KB on the main loop's
256 KiB stack), and since the fix round three words of the reader's (`g_rdt`, `g_rdt_set`, `g_rdt_unsaid`).

**Tests and checkers changed (for the fresh check)**: `tests/pause_test.c` (59 checks, 46 before: [3], [6], [7] rewritten for the CDJ's states, [14]
new), `tests/pause_check.py` and `tests/testdata/sim_pause.txt` (17 checks at 44.1 kHz, 12 before; 3 at 48 kHz), `tests/transport_test.c` ([4]: 22
checks, 21 before), `tests/mdj900_check.py` (its SEARCH check: the tap on the cue point P unchanged, the tap back after it a step where there is one
— clamped at the session's cue, the track's first frame — the held press forward a step on; the first trimmed run below failed its three legs on
the check's first, unclamped wording, before this correction), `tests/deck_test.c` ([24]: 7 checks), `tests/aulog_test.c` (23 checks: [4]'s new one, item 7, and item 11's; its own three locks with the real calls),
`tests/beat0_check.py` and `tests/testdata/sim_beat0.txt` (5 checks), `tests/rdmain_test.c` (21 checks: the stdio hooks, [7]; its own lock with the real call, item 11), `tests/reader_test.c`
([11]'s gate; 53 checks as before), and `verify.sh`'s legs for them (l.179, 315, 615, 633, 655-657, 659, 738, 739, 741, 848, 853, 855, 858, 860, 862,
865: the counts above, each up, and their texts; the lexical reader leg's text and `reader_test`'s [11] text brought to what is checked; no leg
dropped, no grep or bound loosened).

**The room, by building** (2026-12-11, the build container: `release/build_images.sh` into scratch, outside the tree, then the player test image as
`verify.sh` §3 builds it; `work/tp6g/fix/scratch/room/measure.txt`; the images deleted once measured): exit 3, as expected (the add-on's player
changed); the v2 image byte-identical to its pin (e4af1e2f...); the player built twice, identical. **The add-on: 7,284,407 B, 58,439 B of room**
(6g: 59,342 B; A60: 62,650 B), still the binding limit; **the player test image: 7,279,731 B, 63,115 B of room** (6g: 63,645 B). Not pinned,
not cleared, never to be flashed: the add-on built here sha256 3c819c37...; the player test image 0574c3fc...; the ARMv5 player cc7dc9fb...
(of the five binaries only the player differs from 6g's: `mdj_probe`, `mdj_netd`, `mdj_input_test` and `mdj_output_test` byte-identical).

**The CPU** (`cpu_bench keylock_deck`, qemu-arm's exact ARM926 instruction counts, 256-frame periods; `verify.sh`'s leg pins its bounds; `work/tp6g/fix/scratch/cpu/now.txt`): paused in CDJ mode at +6 % 98,964 instructions a period (17.0 M a second)
against 98,108 playing (6g: 98,919); with MASTER TEMPO 226,282 (39.0 M a second) against 226,069 playing (6g: 226,277); at 0 % 1,835 a period (6g:
1,791; playing 979), with MASTER TEMPO 218,446 (6g: 218,441); VINYL's silent pause 1,192 (1,658 with MASTER TEMPO); the largest periods 99,498 and
255,564 (6g: 99,442 and 255,508). The
steady stutter costs what 6g's did within 45 instructions a period; a fast jog's chunks end at block starts only while the read point is 60
blocks behind (not benched: a few periods at a time).

**The gate** (the build container, the gate container; the gate VM's run comes later): three trimmed runs, one at a time, each on a fresh copy of the tree
(`cp -a`) with, outside it, `verify_trim.sh`, the tree's `verify.sh` less §4 alone (the logger's test needs mknod; `mk_trim.sh` checks nothing else
differs), run by `run_trim.sh` as root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, a 7 GB tmpfs work directory (`work/tp6g/fix/scratch/vt/`,
`vt2/`, `vt3/`), each against 6g's builder's run (460 PASS, 21 FAIL, 0 skip: test player 6d's 19 container failures, imgverify's setuid one and
the add-on pin's). The first (2026-12-11 10:02-10:57 UTC, a copy from before the round's last changes): 456 PASS, 25 FAIL, 0 skip; five new, the
MDJ-900 session's legs (host, the first unit's keymap, ASan+UBSan, 32-bit, ARMv5), all on `mdj900_check.py`'s SEARCH check as first worded (it
wanted the tap back a whole step behind the cue; the session's cue is the track's first frame, where the step is clamped: the player right, the
check wrong; corrected, it passes on that run's five outputs), and one of the 19 passing (the network session's second ThreadSanitizer leg).
The second (10:58-11:53 UTC, the final tree but item 11): 460 PASS, 21 FAIL, 0 skip; the MDJ-900 legs passing; one new, the ARMv5 `aulog_test`
(leg 741: item 11), and one of the 19 passing (TSan, Addendum 58 review F17's claim word). **The third, on the final tree** (12:59-13:56 UTC; the
copy identical to the tree, which changed after it only in this paragraph, item 7's note of the count and HANDOVER's line of the run): **460 PASS, 21 FAIL, 0 skip, the 21 6g's
builder's by name** (none new, none gone; leg 741 passing, 23 checks). Each run's images: the v2 image e4af1e2f... (byte-identical to its pin), the
add-on 3c819c37... and the player test image 0574c3fc... (those of the room's build above).

**Not verified**: anything on a unit (the stutter's sound, the fast jog's skips and the CUE behaviour on the MDJ's DAC and jog, by ear); the 60-block
threshold (MORE.md's estimate, medium certainty: the CDJ's exact rule is not known); the CDJ in VINYL mode at a cue point and its CUE in pause there
(not measured: VINYL kept as before); the CDJ's own CALL on a paused deck sets the cue and stands silent, ours keeps the stutter at the called point
(6g's choice, unchanged); a fast jog with the tempo off 0 % or MASTER TEMPO on, and 48 kHz on a real CDJ (not measured: the same block rule here);
the full `verify.sh` with §4 and the legs the container cannot run (the gate VM's development run, its copy pinned to the add-on it builds).

**For Sander's ear (choices made here, none against a recorded decision)**: (a) VINYL mode's CUE in pause previews while held, as before (the CDJ was
measured in CDJ mode only); (b) on its cue point in CDJ mode CUE previews from the cue as it is — QUANTIZE no longer moves a cue the load or AUTO
CUE left between beats onto the beat at that press (the CDJ's cue state sets nothing); away from it (after CALL, a beat jump, the track's end) the
cue is set there, snapped, and previewed, as before; (c) the tap on a cue point starts the loop at once, as 6g did (the CDJ's DSP blanks its queue
first, about 27 ms, unheard after silence); (d) the fast jog's jump comes at the first block 60 or more behind P (the CDJ's measured lags at a jump:
59 and 62).

## 12. The fresh check of the fix round, its five lows fixed (2026-12-11)
The fresh check of §11 (DECISIONS Q69; `work/tp6g/patches/CHECK2_6G.md`, 14:00-14:31 UTC, its work in `work/tp6g/check2`): 0 high, 0 medium,
5 low; every item of §11 fixed as claimed, every revert failing its tests with the counts stated, no gate leg loosened, room, pins and hashes
reproduced. By Q69 the lows are fixed and recorded here without a new review round; the tests and checkers they change get one fresh agent's check.
Built on the fix round's tree (its state before this section: `work/tp6g/snap_fix`); the patch against it `work/tp6g/patches/O3_fixes.patch`,
against main (d3ad352) `work/tp6g/patches/O3.patch`. Line numbers here are this section's (§11 keeps the fix round's). Still no boot-path
file, builder, packer, `player/onbox/*`, `atomics*.c` or `firmware/*` changed, no pin moved; the mutants outside the tree
(`work/tp6g/fix/scratch/`).

**L1. A load without AUTO CUE stood on a cue point.** The fix round's `mdj_deck_init` set `stut_cue` for every load, so with AUTO CUE off
the jog was ignored after a load, a SEARCH tap left P and CUE previewed, where the CDJ stands on a cue only where AUTO CUE or CUE put it
(REPORT.md "Loads", CODE_CHECK.md §5; DECISIONS Q244 gives the paused state to a load without AUTO CUE). Now `app_load_files`
(`mdj_player.c` l.791) pauses the new deck where the load left it when AUTO CUE is off (`mdj_stut_here`, `mdj_deck.h` l.298: paused the CDJ's
way, P unchanged; the SEARCH tap on a cue point, l.308, now calls it, unchanged): the jog and a SEARCH tap move P and the loop follows, CUE
sets the cue. With AUTO CUE on the deck stands on the cue AUTO CUE placed, as before: the first sound or the first memory cue, or the track's
start where it found neither (its log line says which). VINYL mode: paused, silent, as its pause always was. **Test**: `pause_check.py
--load on|off` on the new `tests/testdata/sim_pause_load.txt` through the player (`--unit 0x0d`, the ramp track), in legs 853 (host,
ASan+UBSan, 32-bit) and 855 (ARMv5), every output bit-identical across the four builds: on, the settings' default (2 checks): the load on
the cue AUTO CUE placed, silent, a JOG of 384 counts ignored, P unchanged; a SEARCH tap leaving P; off, `--settings` with `auto_cue=0` (4
checks; a fresh file each run, as the sim writes the file back): the JOG moving P 27 half-frame steps and the loop following (5 whole passes
of [P - 7644, P)); a SEARCH tap a step (+294), the loop there (5 passes); CUE setting the cue at P, the last frame faded over 15 frames,
silence while held, no preview; its release, nothing. **Fails without it**: the line taken out (the fix round's behaviour) fails the off
run 3 of 4 (the JOG, the tap, the CUE); every load paused, AUTO CUE or not (a mutant the other way), fails the on run 2 of 2.

**L2. The record about `lockalloc_test`.** §11 item 11 said `la_preset` took its own `la_omx` through the player's wrappers and that the
test's hooks counted it: neither. `lockalloc_test.c` undoes the player's lock and hook macros right after including it (l.138-140), so l.169
calls the plain `pthread_mutex_lock`. Item 11 corrected (the fix round's report said the same; not in the tree).

**L3. The MDJ-900 session's SEARCH back step tested again.** In the fix round the session's cue was the track's first frame, so the tap back,
then before the held press, was clamped there and `mdj900_check.py` wanted +0: a back tap that did nothing passed. Now `sim_900.txt` taps back
after the held press (the tap forward on the cue point at 15550 ms, the held press 15700-16200 with its traces at 15900 and 16100, the tap back
at 16250), from where the scan left P, and the check wants exactly -294 there; its key-edge tables, the paused scan's rate (16100-16200) and
the REV check's times follow the new events. **Fails without it**: a player whose paused CDJ-mode SEARCH-back tap does nothing (a mutant)
fails the SEARCH check (+0 at the tap); the fix round's session and check pass that mutant. The session run outside the tree on the stick
layout of `MDJ_REAL` (`work/tp6g/fix/scratch/m9/`; its log, which names the stick's files, not printed): all 21 checks pass.

**L4. Two timing checks under full CPU load: a known limit, no change.** With six busy loops on six cores the fresh check saw `rdmain_test`
[3]'s "read on after it" (its 20 ms window, `rdmain_test.c` l.392-394) fail 1 of 8 host runs, and `reader_test`'s timing checks ("a read every
4 ms", "every 1.52 ms") 2 of 20 for 6g's build (the control) and 0 of 20 for the round's; none under qemu or unloaded. Neither changed in either
round. A wider window or a retry would loosen them, and no fix that keeps them as tight was found here (they time the reader's own periods
against the scheduler); a gate run beside a fully loaded machine can fail them, which the gate VM's lock (one run at a time) avoids.

**L5. `aulog_test` whole under ThreadSanitizer.** The gate ran only its [1] under TSan (`--ring`, leg 743). Whole, 6g as built gives 27 reports
(24 in the deck lock's holder record: §11 item 11's race) and the fix round's 3: the player's PCM geometry word `au_periods_want`
(`mdj_player.c` l.196, a volatile int) against the test's writes in [3] that stand in for the main loop's (`aulog_test.c` l.328, l.336, as
`app_audio_step` writes it, l.1549) — the audio thread reads it each period and clears a refused request (l.1482, l.1492): the same race
stands between the player's own main loop and audio thread, harmless on the ARM926 (one aligned word) but a data race all the same — and the
test's `g_refuse_periods` (its main thread's write, l.336, against its stand-in ioctl on the audio thread, l.136). Now the main loop's write
and the audio thread's read and write of `au_periods_want` are relaxed atomics (on the ARM926 a plain load and store: no lock, no system
call, SAFETY D5; the start's and the sim's accesses, with no audio thread, stay plain), and the test's two writes and `g_refuse_periods` the
same. **Test**: a new leg, `verify.sh` l.885: `aulog_test` whole under TSan, 23 checks, no report, no suppression (setarch -R as the --ring
leg); added after 6g's legs, as each round adds its legs, so that the line numbers cited above it stay valid (the check proposed beside leg
743, which would move every later one). Seven runs here, 0 reports each. **Fails without it**: 6g as built 27 reports, the fix round's 3
(each run built from `snap_built` and `snap_fix`, outside them).

**The room, by building** (`release/build_images.sh` into scratch, then the player test image as `verify.sh` §3 builds it; the images deleted
once measured; `work/tp6g/fix/scratch/room3/measure.txt`): exit 3 as expected, the v2 image byte-identical to its pin (e4af1e2f...), the player
built twice, identical. **The add-on: 7,284,433 B, 58,413 B of room** (§11: 58,439 B; still the binding limit); **the player test image: 7,279,687 B,
63,159 B of room** (§11: 63,115 B). Not pinned, not cleared, never to be flashed: the add-on 64e7c89e..., the player test image 1e061565..., the
ARMv5 player fc479cb5....

**The CPU** (`cpu_bench keylock_deck`, as in §11; `work/tp6g/fix/scratch/cpu3/now.txt`): all nine figures, mean and largest, the same as §11's to the
instruction (paused in CDJ mode at +6 % 98,964 a period, with MASTER TEMPO 226,282, at 0 % 1,835).

**Tests and checkers changed (for the fresh check)**: `tests/pause_check.py` (`--load on|off`: 2 and 4 checks), `tests/testdata/sim_pause_load.txt`
(new), `tests/mdj900_check.py` and `tests/testdata/sim_900.txt` (the tap back after the held press, -294 wanted), `tests/aulog_test.c` (its two
shared words relaxed atomics; 23 checks as before), and `verify.sh`: legs 315 (its text), 853 and 855 (the load runs and their outputs compared
across the builds) and the new l.885 (`aulog_test` whole under TSan). Nothing dropped, no grep or bound loosened.

**The gate** (the build container, a trimmed run as in §11: a fresh copy, `verify.sh` less §4, as root, `MDJ_DEV=1`, `MDJ_REAL`; one run at a
time; `work/tp6g/fix/scratch/vt4/`; 2026-12-11 15:01-15:57 UTC; the copy identical to the tree, which changed after it only in this paragraph
and HANDOVER's line of the run): **462 PASS, 20 FAIL, 0 skip** (482 legs: 481 and the new one), the 20 among 6g's builder's 21 by name, none
new; one of the container's 19 passing this time (TSan, Addendum 55's beat thread). The new leg passed in the container (`aulog_test` whole
under TSan: 23 checks, no report), so did legs 853 and 855 with the load runs and the MDJ-900 session (315). Its images: the v2 image
e4af1e2f... (its pin), the add-on 64e7c89e... and the player test image 1e061565... (the room's build above).

# Addendum 91 — test player 6h (development)

Sander's decisions behind it: DECISIONS Q251 (2026-12-11 14:54 UTC: CUE/LOOP CALL, "Copy the CDJ": CALL stops on the called point, silent, and makes it the
cue point; a called loop waits armed and PLAY loops it), Q252 (14:54 UTC: the loop-repeat dip, "Copy the CDJ": every loop repeat gets the CDJ's 2 ms dip,
measured more precisely first), Q253 (16:25 UTC: auto-play, "Copy the CDJ": with AUTO CUE off a load onto an empty or cued deck starts playing at once; a
paused deck stays paused, Q244), under his principle W59 (our player copies the CDJ's behaviour); Q111 and Q121 (the jog in pause, slip at PLAY) as they
stand. The spec is the CDJ-2000NXS2's own program measured in its emulator: `work/cdj_pause/CALL.md` (CALL's rule table), `LOOP.md` (the dip's rule
table, `loop/fade_table.txt`, `loop/la/jumps_n.txt`), `REPORT.md` "Loads" and `CODE_CHECK.md` §5 (loads), `MANUAL.md` (the manual's pages 24 and 26),
all outside the tree: their numbers only here. Also the three lows of 6g's last fresh look (`work/tp6g/patches/CHECK3_6G.md`: 0 high, 0 medium, 3 low;
the main session's call of 2026-12-11 ~16:25 UTC: 6g goes to the gate VM's development run as checked, its lows into 6h). Built on test player 6g as
checked (`work/tp6h/base`: Addendum 90 as it stands there; its tree is 6g's after §12) in `work/tp6h/mdj`; the patch `work/tp6h/patches/P.patch`
(`diff -ruN base mdj`). A development player: not cleared, nothing here has run on a unit, and nothing Sander flashes changes (no boot-path file,
builder, packer, `player/onbox/*`, `atomics*.c` or `firmware/*` touched; no pin moved: `release/check_pins.py` PINS CONSISTENT; the v2 image
byte-identical to its pin). Line numbers as built on 2026-12-11 (`src/mdj_deck.h`, `src/mdj_player.c`). Its independent check
(`work/tp6h/patches/CHECK_6H.md`: 0 high, 1 medium, 8 low), Sander's decisions on it of 2026-12-12 01:38 UTC (Q254: no CALL keys on his unit for now;
Q255: the halving's landing waits for the CDJ measured with a beat grid; Q256: the back cue keeps a loop that starts at the cue point) and the fixes:
§9 (its line numbers, as §10's, those of 6h's final tree, `work/tp6h/snap_fix2`, which release A61 keeps: corrected there, its fresh look's L-C, Addendum 92). Q255's measurement failed; Sander's Q257 of 11:17 UTC ("In phase now, measure later"): §10.

## 1. CUE/LOOP CALL as the CDJ (Q251; CALL.md's rule table)
Before, `mdj_mem_call` jumped to the stored point and kept doing what the deck did (playing on; paused, 6g's stutter there), the cue point unchanged; a
memory loop became the active loop; and during loop playback the buttons called the next or previous point. Now (`src/mdj_deck.h` l.604):
- **Playing, paused (the stutter) or standing on a cue point**, a CALL stands the deck **silent on the called point**, a hard cut (the next frame out is
  an exact zero: no CUE fade, no VINYL brake, no PLAY zero), and **the point is the cue point** (the old one gone: a back cue returns there): the CDJ's
  "stopped at a cue" (6g's `stut_cue`: in CDJ mode the jog ignored, a SEARCH tap starts the stutter with P unchanged, CUE previews from the point while
  held). CALL back takes the nearest stored point more than 50 ms before the playhead (standing on one, the one before), forward the nearest after;
  none that way: nothing at all (as before). The relocation is `mdj_deck_seek`'s (the stretcher's look-ahead dropped, the dip's state with it); SLIP:
  the deck stands, nothing runs on behind it (`slipping`, SLIP PAUSE off, the shadow the clock), and PLAY then starts from the point (a called loop
  slips from that PLAY on, Q121's rule). The CDJ, every case (CALL.md §1-§3): the hard cut 34-57 ms after the key, silence, MAIN in "stopped at a cue",
  the cue moved; ours acts at the next render.
- **A stored loop**: standing silent on its in-point (the cue point) with the loop armed (`loop_active`); **PLAY loops at once** from the in-point
  (no fade-in: its first pass a copy of the track, the dip only at its repeats, §2); **a back cue keeps it armed** (`mdj_cue_press` l.461: a back cue
  keeps every active loop whose in-point is the cue point — the called loop's, and as well a loop set by LOOP IN or AUTO LOOP on the cue point or a hot
  loop starting there, whose PLAY then loops too; the CDJ's LOOP IN sets the cue there too and its back cue kept that loop, LOOP.md §4, CALL.md §4).
  **What changed against 6g**: 6g's back cue cancelled any active loop (PLAY then played on from the cue, unlooped); 6h cancels only a loop that does
  not start at the cue point. Sander's decision **Q256** (2026-12-12 01:38 UTC: "Copy the CDJ"; the check's L1, §9). PLAY loops again; **CUE held
  previews it, looping**, its release back on the in-point, armed.
- **During loop playback** (the deck playing, not a CUE preview, a loop active) the buttons are LOOP 1/2X (back) and 2X (forward), no call (the manual
  p.24, CALL.md §4: medium, one press each): `mdj_loop_halve`, `mdj_loop_double`, with the halving's jump of §2 when the new end lies behind the playhead.
  During a CUE preview (the CDJ's state 8, not loop playback: not measured) and paused inside a loop, CALL calls.
- **VINYL mode the same**: the hard cut (no brake ramp), and **PLAY from the called point starts without VINYL's start ramp** (`call_cue`, l.436:
  standing on the cue point a CALL set; CALL.md §6). (The CDJ in F1/F2 also started without a ramp from a cue point set by CUE in pause, at its knob's
  minimum: ours keeps the start ramp there, as before — for Sander, below.)
- **Hot cues unchanged**: a hot cue jumps and plays at once (a hot loop as a loop), as before; the CDJ's hot cues were not measured (CALL.md's
  limits). The difference is the CDJ's own: CALL stands still on a point, a hot cue plays from it.
- **The MDJ-900's panel has no CALL (nor MEMORY) button** (`mdj_keymap.h`'s `mdj_900`): CALL is reached only through `MDJ_KEYMAP.txt` (`CALL_PREV=`,
  `CALL_NEXT=`), the memory points from the rekordbox export, and the sim's `CALL -1/1` and `MEM` events. Sander's decision **Q254** (2026-12-12 01:38
  UTC): **no CALL keys on his unit for now** — the CALL code stays as built, nothing on his stick maps it (MIDI and LINK keep doing nothing).
- **Test**: `tests/calldip_test.c` [1]-[8] (24 of its 46 checks; 25 of 55 since §9): CALL back while playing (the track bit for bit up to it, exact zero from the next
  frame, standing on 200,000, the cue there; PLAY from it at once, bit for bit; a back cue there with the 16-frame fade); the stutter cut hard; on a cue
  point five presses back (the stored loop's in-point armed among them, nothing past the first) and four forward; on the point the jog ignored, a SEARCH
  tap starting the stutter with P unchanged, CUE previewing and its release fading back; the stored loop (armed, PLAY looping at once with the dip at
  each repeat, a back cue keeping it armed, PLAY again, CUE held previewing it through its repeat); CALL during loop playback halving and doubling,
  calling during a preview and paused; VINYL with a brake and a start of 50 ms (the hard cut, PLAY from the point bit for bit at once; the control:
  PLAY after a plain pause still ramps; since §9 a loop playing with PAUSE's brake under way: CALL calls); a hot cue as before; MASTER TEMPO cut hard. `tests/calldip_check.py` on `tests/testdata/sim_calldip.txt`
  through the player (10 checks, §2 too): MEM stores the loop and a cue; CALL back while playing, exact zero from its block, standing on the memory
  cue; PLAY from it bit for bit; CALL back standing on it: the stored loop, armed, the cue point moved there; PLAY looping at once; a back cue keeping
  it armed; PLAY looping again; CALL back during loop playback (LOOP 1/2X with its jump), CALL forward (2X). `tests/deck_test.c` [9]: CALL on the hot
  loop playing is now LOOP 2X (it was "does nothing": no memory points), out of the loop it does nothing (a check more). `transport_test` [8] (6g's
  PLAY in phase onto a called loop) passes unchanged. **Fails without it** (mutants on copies, `work/tp6h/scratch/mut/mut.py`, results
  `mut_all.txt`): CALL as before 6h, 17 of `calldip_test`'s checks and 8 of the sim's 10; a back cue cancelling the called loop, 4 and 4; CALL
  during loop playback calling, 3 and 2; VINYL's start ramp after a CALL, 1; CALL with the CUE fade instead of the hard cut, 3 and 1.

## 2. The loop-repeat dip (Q252; LOOP.md's rule table, S(x) = 3x^2 - 2x^3)
- **The rule** (`mdj_deck.h` l.636-689, `mdj_deck_render_raw` l.1133-1193): at every repeat of a loop long enough, its last N frames of the track scaled by
  S(j/N), j the frames before its last frame, which is an **exact zero**, and the next pass's first N - 1 frames by S((i + 1)/N); N = 1 ms of the track
  (`MDJ_DIP_N`: 44 at 44.1 kHz, 48 at 48, 96 at 96); each pass exactly out - in long (nothing inserted: the zero is the loop's own last frame). It is
  applied to the frames the clock renders (`mdj_dip_apply`), by each frame's source position, before MASTER TEMPO's stretcher and on its input: so
  it **scales with the tempo** (44 / s output frames a side) and **goes through the stretcher** (smeared there), as LOOP.md measured. The gains in Q15
  (`mdj_dip_s`: x in Q24 by N's reciprocal, x^2 (3 - 2x), within half a step of S; one 32-bit division a call, none a frame: the ARM926 has no
  divider; a jump's hold divided a frame until §9); its 43 gains within 1.6e-5 of LOOP.md's measured table (`fade_table.txt`: the CDJ's to 6e-6). The same in VINYL mode (LOOP.md: identical).
- **By source position, not tap by tap**: the brief's wording is "applied on the track's frames before the tempo resampling". Off tempo 0 the deck
  scales each output frame by S at its own source position, where scaling the track's frames first would scale each of the resampler's 16 taps by its
  own frame's gain. At tempo 0 (whole frames: the sinc's phase 0 is the unit impulse) the two are the same, bit for bit. A scratch experiment
  (`work/tp6h/scratch/exp/taps.c`, `taps.txt`: a 46,054-frame loop, the taps scaled one by one over the loop's virtual stream, its end then its
  start, against the deck): a 5 kHz tone at -0.8 dBFS within 3 and 30 steps of 16 bits at +8.9 % and -8.9 % (0.01 and 0.09 % of full scale); white
  noise to 22 kHz within 430 and 3,209 steps (1.3 and 9.8 %) at single frames of the dip's steepest part. Both scale with the tempo and go through the
  stretcher (the brief's reasons); the CDJ's ±8.9 % measurement (a tone: smoothstep over 40.40 and 48.25 output samples) fits either. Chosen for the
  real-time path (no staging buffer from the window at each seam); the tap-by-tap form is a change of `mdj_deck_render_raw` if Sander wants it. The check measured it again (§9, L4): white noise to 22 kHz 12.2 % at
  +8.9 %, so the 1.3 % above is about ten times low; kept as built.
- **Which loops** (`mdj_dip_loop`, `MDJ_DIP_MIN`): 4,096 frames of a 44.1 kHz track and longer (92.9 ms of the track, scaled by the rate: 4,459 frames
  at 48 kHz), not REV. LOOP.md's measured lengths: none at 3,864 frames and below when halved, the dip at 4,107 and above; hand-set none at 3,724,
  the dip at **3,846**, which this boundary misses (it dips there on the CDJ, not here): 25 of the 26 measured lengths matched; **the boundary is
  approximate** (LOOP.md: "the boundary medium"; halved and hand-set differ on the CDJ). A shorter loop joins hard, as before, the full 2 ms or nothing.
- **The CDJ's jumps** (LOOP.md §4), each **the last frame rendered held and faded** by 1 - S((k + 1)/M), then zeros, then the track faded in by
  S((i + 1)/N) from the landing (`mdj_dip_jump`; LOOP.md left the fade's content "open": its own frames, `loop/la/jumps_n.txt`, show the last sample
  held — both channels in one ratio, 0.120544 x 0.99847 = 0.120360 — so the hold is the CDJ's, read from its data here):
  - **the first repeat after LOOP OUT with the playhead already past the end** (`dip_first`, set by LOOP OUT and AUTO LOOP when the end lies at or
    behind the playhead; a loop long enough): at once 43 frames down (M = 44), 2 zero frames, the loop from **in + 33** frames of 44 (36 at 48 kHz),
    the regular dip from its first repeat on. The overshoot past the end is carried, as the loop's wrap always carried it: unquantized it is under a
    frame (our out-point is the clock's frame at the key; the CDJ's was its 17 ms key latency, not carried), so the landing is in + 33 as measured; with
    QUANTIZE's end snapped up to half a beat behind the playhead (not measured: the CDJ's tracks had no beat grid) the landing is in + that part + 33,
    the place in the beat kept, as before;
  - **a halving whose end lies behind the playhead** (since §9 also less than N frames ahead of it: L8) (`mdj_dip_shrunk`: LOOP 1/2X, CALL back
    during loop playback, a smaller BEAT LOOP size): since §9 first the track on for 18 frames by S(j/44) from j = 43 down (the CDJ's pre-fade: L3),
    then its last frame held and 87 frames down (M = 88), 10 zero frames, the loop from **in + 69** (75.3 at 48 kHz: 1.56 ms of the track), the overshoot not carried, as measured (8,810 frames past the new end there,
    landing at in + 69): before 6h the render wrapped such a loop to in + (the playhead - the new end), the place in the beat kept. **With QUANTIZE on
    and a beat grid it lands in phase instead since §10** (DECISIONS Q257, after Q255's measurement failed; the check's M1, §9). **The trigger is inferred** (medium): the CDJ also jumped at every halving to 1,439 frames or less and at the first two doublings from its shortest loop, not copied
    (a halving with its end ahead, N frames or more since §9, and every doubling: no jump here); a halving behind the playhead jumps at any length (the CDJ's did on short loops);
  - **SLIP's return from a loop** (`mdj_loop_exit`): 43 frames down, 2 zero frames, the track faded in from where it would have been — the clock runs on
    through the 45 frames (`dip_adv`), so the landing stays on the background (LOOP.md: 43 down, 2 zeros, 43 up, one sighting; its fade-out's content
    taken as the first repeat's hold).
  **+33, +69 and the halving's trigger are LOOP.md's medium-certainty items: implemented as measured.** The hold and zero counts are output frames (the
  DAC's 44.1 kHz; the CDJ's 48 kHz path runs its DSP at 96 kHz: its counts there not measured for the jumps).
- **No dip**: LOOP IN (nothing changes), EXIT (no fade, no zero; the old end played through: an EXIT inside the loop's last millisecond ends its fade-out
  at once, a step back to full level, not measured on the CDJ), PLAY from the in-point (after a back cue or a CALL: no fade-in), RELOOP from outside the
  loop (a hard jump, full level both sides), every relocation (a hot cue, CALL, a beat jump, a cue: `dip_gen` against `jump_gen`, l.1133; pinned since §9: `calldip_test` [18]), **REV in a
  loop: the hard join kept** (LOOP.md could not make the emulated deck play backwards: not measured), and **the pause's stutter keeps its hard seams**
  (Q241: another mechanism, `mdj_stut_loop`, untouched).
- **48 kHz**: N = 48 frames of the track, through the source/output ratio (88.2 output frames a dip at tempo 0); **MASTER TEMPO**: through the stretcher,
  one dip a pass; its bottoms at tempo 0 0.000 (the CDJ's 0.006-0.007), at +8.9 % 0.000-0.576 by the pass (the CDJ's 0.21-0.23 over 330-385 samples):
  two different stretchers (ours SoundTouch's TDStretch).
- **What else sees it**: the sim's self-check leaves a dip's hold and fade-in out of its comparison (`mdj_player.c` l.2279), as 6g's PLAY zero and CUE
  fade; the output clock models a halving's jump as a wrap for the one period it happens in (re-anchored at the next: the beat walk's known jump class,
  HANDOVER §9 item 1); the stretcher's look-ahead counts a jump's 45 or 97 hold frames as rendered track (the heard position up to 2 ms off for a
  moment after a jump with MASTER TEMPO); 16 bits round the frames within about a tenth of a frame of the zero to 0 off tempo 0 (the CDJ's 24-bit
  output kept 0.0001-0.0003 there).
- **The real-time rules** (SAFETY D5): integers, a copy of nothing, one 32-bit division a chunk in a zone, no allocation, no lock, no print, no
  system call; the 1 ms reader's CALL and LOOP 1/2X under the deck lock the same (its keys: `rdmain_test` [7] acts on all 38 from four states).
  `lockalloc_test --sim` on `sim_calldip.txt` and `sim_pause_loadoff.txt` counts no allocator call and no print under the deck lock (a new leg).
- **Test**: `calldip_test` [9]-[17] (22 checks; [9]-[18] 30 since §9): LOOP.md's N1 loop (46,054 frames) at tempo 0, five passes frame for frame (the copy, the 44 gains, the
  exact zero, the 43 of the fade-in); the 43 gains against LOOP.md's table; 28 lengths, every one from 4,096 dipping and every shorter one joining
  hard (the CDJ's 26 measured: one missed, 3,846); ±8.9 % on a level track (every output frame the level times S at its source position within 1.5
  steps, dips 88 / s frames wide, a pass every 46054 / s frames); 48 kHz (N = 48); VINYL as CDJ mode, bit for bit; MASTER TEMPO at 0 and +8.9 % (one dip
  a pass through the stretcher); the first repeat after LOOP OUT (the held frame, 2 zeros, in + 33) and with QUANTIZE's end behind (in + the part of
  the beat + 33); the halving behind the playhead (87, 10 zeros, in + 69), ahead and doubling (no jump), CALL back during loop playback the same
  halving; no dip at LOOP IN, EXIT, PLAY from the in-point, RELOOP, REV, the stutter in a loop, a hot cue in a fade-in; SLIP's return (43, 2 zeros, the
  shadow + 45 faded in). Through the player (`calldip_check.py`): LOOP IN and OUT through the MDJ-900's panel at the playhead (the first repeat's
  jump, then whole passes with the dip), the called loop's repeats, the halving's jump. `tests/stream_test.c` [3] (an 8-beat loop through the
  decoded window) compares the dip's frames as the deck makes them (`mdj_dip_s`), the rest bit for bit as before (it compared every frame bit for bit:
  435 frames differed at the dips). **Fails without it**: the dip off, 15 of `calldip_test`'s checks and 3 of the sim's; the zero a frame late, 11; the
  boundary at 3,846, 1; no first-repeat jump, 2 and 1; landing on the in-point (no +33), 2 and 1; no halving jump, 2 and 1; the halving wrapped in
  phase as before, 2 and 1; no fade-in after a repeat, 12 and 2; no dip at SLIP's return, 1; the clock not run on through it, 1; REV dipping, 1.
- **Cost** (`player/bench/cpu_bench.c keylock_deck`, its new events 8 — a 0.1 s loop, 4,410 frames, repeating with the dip — and 9 — the same loop 4,000
  frames long, under the dip's length: its hard join, the control —; qemu-arm's exact ARM926 counts, 256-frame periods; `work/tp6h/scratch/cpu.sh`):
  at +6 % 99,482 instructions a period on average against 98,602 for the hard join (+0.9 %), the largest period 107,043 (99,187); with MASTER TEMPO
  226,559 (226,036: +0.2 %), largest 278,949 (270,869); at 0 % 2,328 (1,473), largest 10,274 (2,103) — a dip costs about 8,000 instructions, under 20 µs
  of the ARM926 at its 454 MHz, against the 5.8 ms period. Playing without a loop: 1,050 a period at 0 % (6g: 979) and 98,179 at +6 % (98,108): the
  render's new checks, about 70 a period. 6g's stutter: 1,842 a period at 0 % (6g: 1,835), 98,971 at +6 % (98,964), 226,276 with MASTER TEMPO
  (226,282). A new leg pins the dip's: at most 2 % more than the hard join on average and 20,000 instructions more in the largest period, at +6 % and
  with MASTER TEMPO, and more than the hard join on the plain path (the measure sees the dip).

## 3. Auto-play with AUTO CUE off (Q253; REPORT.md "Loads", CODE_CHECK.md §5) and 6g's fresh look's L-a
`app_load_files` (`mdj_player.c` l.746, l.795, l.812) reads the deck before the load, under the lock: **empty** (no track) or **standing on a cue
point** (`stut_cue`, not playing): with AUTO CUE off the new track **plays at once**, as the CDJ's (REPORT.md: "an empty or cued deck auto-plays the
new track"): PLAY (`mdj_play_pause`) and its start in phase with BEAT SYNC (`app_sync_align`), as the key, once the decoder runs, and a line ("load:
AUTO CUE off, the deck was empty: playing at once, as the CDJ"). **A paused deck** (the stutter, or VINYL's silent pause) **stays paused** where the
load left it, as 6g's second fix round made every such load: the jog and SEARCH move P and the loop follows, CUE sets the cue, and its stutter is
silent there (the slice before the track's start, Q244: the CDJ played the previous track's end, CODE_CHECK.md §5). **A load onto a playing deck**:
not measured on the CDJ (REPORT.md's loads: empty, cued, paused): ours as before — the browser's LOAD (LOAD LOCK off) leaves the new deck paused at the
track's start (AUTO CUE off) or on its cue (on): the music stops; TRACK SEARCH and play mode CONTINUE set the new deck playing as they did. A deck stopped
at the track's end (SINGLE) is neither of the CDJ's states here (6g): paused as before (not measured). AUTO CUE on: unchanged. **L-a** (CHECK3_6G.md:
"as the CDJ" was half true): the wording follows — `mdj_player.c`'s comment, `sim_pause_load.txt`'s header (now the AUTO CUE on session alone),
`pause_check.py`'s docstring and checks, `README.md`, HANDOVER. **Test**: `pause_check.py --load off` on the new `tests/testdata/sim_pause_loadoff.txt`
(8 checks; before, `sim_pause_load.txt`'s 4): the load onto the empty deck (the session's `--track`) playing at once from frame 1 bit for bit, its
line; PAUSE (908 zeros, the stutter); the ramp loaded again onto the paused deck: paused at frame 1, **silent from the load to the JOG** (44,032 frames:
6g's fresh look's L-c (i)); the JOG, the SEARCH tap, CUE and its release as before; the ramp loaded onto the deck standing on that cue: playing at once,
bit for bit to the end, its line. The on run (`sim_pause_load.txt`, 2 checks) unchanged, its audio bit for bit 6g's. **Fails without it**: no
auto-play (6g's rule), 3 of the 8; auto-play onto a paused deck too, 6; the slice before the start not silent (CHECK3_6G.md's mC3), 1 (the silence
check: the old off run passed it).

## 4. 6g's fresh look's L-b and L-c (CHECK3_6G.md)
- **L-b**: `au_xrun_seq`, `au_periods_now` and `au_lat_frames`, which the audio thread writes and the main loop reads, are relaxed atomics on both
  sides (`mdj_player.c` l.313, l.343-344, l.1486, l.1498, l.1540, l.1558-1559), as `au_periods_want` since 6g's second fix round; the start's and
  the sim's accesses (no audio thread) plain; the block's header comment (l.193-196) says so ("single-writer plain words" was wrong for
  `au_periods_want`). **The ARMv5 code** (the image's flags, zig cc -S with line markers: `work/tp6h/scratch/lb_asm.txt`): each access one plain ldr
  or str, no call, no lock — the audio thread (its base r11) `str r10, [r11, #1948]` (`au_periods_now`) and `str r0, [r11, #1956]` (`au_lat_frames`)
  at its start and its reopen, `ldr r5, [r11, #1952]` and `strne r9, [r11, #1952]` (`au_periods_want`), `str r0, [r11, #1944]` (`au_xrun_seq`); the
  main loop (its base a + 91,768: the same words) `ldr r3, [r1, #1792]` (`au_xrun_seq`), `ldr r3, [r1, #1796]` (`au_periods_now`), `str r4, [r1,
  #1800]` (`au_periods_want`) in `app_audio_step`, `ldr r3, [r7, #1804]` (`au_lat_frames`) and `ldr r0, [r7, #1796]` (`au_periods_now`) in
  `app_out_lead`, `ldr r0, [r11, #1764]` (`au_lat_frames`) in `app_dac_pos`. **Test**: `tests/aulog_test.c`'s main loop pass (every 2 ms) now also runs
  the main loop's own readers of these words, `app_out_lead` and `app_audio_step` (its step-up held off by a step "just made", so its one line says
  so: the test's own step-up follows), and a check counts them (24 checks, 23 before: legs 738, 739, 741 and 885 repinned). **Fails without it**:
  each of the three words plain again, `aulog_test` whole under ThreadSanitizer (leg 885) gives a report in 3 runs of 3 (`au_xrun_seq` at l.1540,
  `au_periods_now` and `au_lat_frames` at l.1486); with the relaxed atomics 0 reports in every run.
- **L-c (i)**: §3's silence check.
- **L-c (ii)**: `verify.sh` unsets `ASAN_OPTIONS`, `UBSAN_OPTIONS`, `TSAN_OPTIONS`, `LSAN_OPTIONS` and `MSAN_OPTIONS` before its first leg, on its line 35
  (the line it shares with `PYTHONDONTWRITEBYTECODE`: no line number below moves). Every leg runs in a subshell of the run (`chk`'s `( eval ... )`),
  so the one unset clears them for every sanitizer leg, those added later included, where the brief's `env -u` would be a prefix on each of about 50;
  a leg that wants an option still sets its own (`ASAN_OPTIONS=detect_leaks=...`, `TSAN_OPTIONS=suppressions=...`). Strengthening only. A new leg
  pins it (the unset before the first `chk`, and none of the five set in the leg's own subshell). **Shown** (`work/tp6h/scratch/envdemo.txt`): a
  racing build (`au_xrun_seq` plain) with `TSAN_OPTIONS=report_bugs=0` in the caller's environment passes leg 885's check without the unset and fails
  it with it; the tree's build passes.

## 5. The room, by building
`release/build_images.sh` into scratch (a copy of the tree; `work/tp6h/scratch/room/measure.txt`), then the player test image as `verify.sh` §3 builds
it; the images deleted once measured: exit 3, as expected (the add-on's player changed); the v2 image byte-identical to its pin (e4af1e2f...); the player
built twice, identical; of the five binaries only the player differs from 6g's. **The add-on: 7,287,299 B, 55,547 B of room** (6g: 58,413 B; 2,866 B
less), still the binding limit; **the player test image: 7,282,557 B, 60,289 B of room** (6g: 63,159 B). Not pinned, not cleared, never to be flashed:
the add-on 844f903f..., the player test image 5308006b..., the ARMv5 player a20b1c73....

## 6. Tests and checkers changed (for the next check)
New: `tests/calldip_test.c` (46 checks), `tests/calldip_check.py` and `tests/testdata/sim_calldip.txt` (10 checks), `tests/testdata/sim_pause_loadoff.txt`.
Changed: `tests/pause_check.py` (`--load off` on the new session: 8 checks, 4 before; its docstring), `tests/testdata/sim_pause_load.txt` (its header and
comments only: the on session), `tests/aulog_test.c` (the main loop's readers each pass; 24 checks), `tests/stream_test.c` ([3] with the dip),
`tests/deck_test.c` ([9]: CALL on the hot loop is LOOP 2X; a check more), `player/bench/cpu_bench.c` (`keylock_deck`'s events 8 and 9). `verify.sh`:
line 35 (the unset); legs 853 and 855 (the off run on `sim_pause_loadoff.txt`, 8 checks; their texts); legs 738, 739, 741 and 885 (`aulog_test`'s 24
checks; their texts); new legs at the end, after 6g's (l.888-914): `calldip_test` on the host and under ASan+UBSan with leak checks, as 32-bit and as
ARMv5 under qemu (the same output); `sim_calldip.txt` through the host, ASan+UBSan and 32-bit players and the ARMv5 one (10 checks, the audio the same);
`lockalloc_test --sim` on `sim_calldip.txt` and `sim_pause_loadoff.txt`; the dip's cost on the ARM926; the sanitizer options' pin. No leg dropped, no
skip added, no grep or bound loosened; every count repinned up. The fix round's: §9.

## 7. The gate
In the build container (the gate container; the gate VM's run comes later), as 6g's rounds: a fresh copy of the tree (`cp -a`, `work/tp6h/scratch/vt/tree`)
and, outside it, `verify_trim.sh`, the tree's `verify.sh` less §4 alone (the logger's test needs mknod, which the container refuses; `mk_trim.sh`
checks that nothing else differs), run by `run_trim.sh` as root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, a 7 GB tmpfs work directory, nothing
else running: **2026-12-11 23:41:07 - 2026-12-12 00:37:51 UTC, 469 PASS, 21 FAIL, 0 skip** (exit 21; 490 legs: 6g's 482 and 6h's 8 new). **The 21
are 6g's builder's 21 by name** (their first 120 characters identical to `work/tp6g/fix/scratch/vt3/vt.log`'s): test player 6d's 19 container
failures (`ledproto_test` in its four builds, TSan's six, `tools/mdj_net.py` end to end, the boot emulator under ash and under dash and the boot
soak, `stick_test` and the ARMv5 `hatch_test`/`stick_test`, the unreadable pair file, the two locked-RAM legs), imgverify's "unpacked tree vs cpio
read" (the container's unpack drops two setuid bits) and the add-on pin leg (a development player's add-on is not the released one); none new.
TSan's Addendum 55 leg, which passed by chance in 6g's last run, failed here as in its builder's. Passing among the rest: every leg of §1 and §8's
syscall audit, `lockalloc_test` in its four builds and every sim session through it, `rdmain_test` (the 1 ms reader acting on CALL and LOOP 1/2X among
its 38 keys), 6g's pause legs (853 and 855 with the AUTO CUE off session's 8 checks), the `aulog_test` legs with their 24 checks (738, 739, 741 and
885, whole under TSan: no report), `deck_test`, `stream_test` and `transport_test` in their builds, the CPU legs (6g's stutter and keylock bounds as
before), every one of 6h's eight new legs (the dip's cost: 99,482 against 98,602 a period at +6 %, 226,559 against 226,036 with MASTER TEMPO), the
library scan and the docs legs; the copy left as found. Its images: the v2 image e4af1e2f... (its pin), the add-on 844f903f... and the player test
image 5308006b... (§5's build: reproducible). After the run the tree differs from the copy only in this addendum (three figures of §2 and §6
corrected, and this section) and HANDOVER's line of the run. `release/check_pins.py`: PINS CONSISTENT.

## 8. Not verified, and choices for Sander's ear (none against a recorded decision)
- Anything on a unit: the dip on the MDJ's DAC (by ear: a soft 2 ms dip at each repeat of a loop of 93 ms and more, where a hard join clicked or
  not, as on a CDJ); CALL: none on his unit for now (Q254; no CALL button on the MDJ-900's panel); the auto-play; the CDJ's own CALL and loops on a real
  NXS2 (all measured on its program in the emulator).
- Medium certainty, implemented as measured: +33, +69, the halving's trigger, SLIP's return (one sighting); the boundary approximate (3,846 missed).
- Chosen here: the dip by source position off tempo 0 (§2); a halving behind the playhead restarts the loop near its in-point as the CDJ's (before,
  in phase: with SYNC a halving in a loop's second half now moves the place in the beat by up to half the new loop, as the CDJ measured without a beat
  grid; with QUANTIZE and a beat grid in phase since §10, DECISIONS Q257); QUANTIZE's LOOP OUT behind the playhead keeps the place in the beat (not measured); EXIT inside a fade-out ends it at once; CALL during a CUE
  preview calls; CALL with SLIP ends the slip; PLAY from a cue point set by CUE (not by CALL) in VINYL mode keeps VINYL's start ramp (the CDJ started
  without one in CALL.md's F1/F2, at its knob's minimum: for his choice).
- Known differences kept (not asked, the brief's scope): the CDJ's LOOP IN also sets the cue point (LOOP.md §4; ours does not); its LOOP 1/2X keeps
  the exact fraction and stops at 294 frames (ours floors and stops at 64); a track with stored points loads onto the first of them (CALL.md §7: ours
  with AUTO CUE's level MEMORY).
- The full `verify.sh` with §4 and the legs the container cannot run: the gate VM's development run (its copy pinned to the add-on it builds, as for
  every test player); an independent check of this round (Q69: the gate's checkers changed: `verify.sh`, `pause_check.py`, `aulog_test.c`,
  `stream_test.c`, `deck_test.c`, the new tests): done, §9; next a fresh look at the fix round's changed tests and checkers (§9's list).

## 9. The independent check and the fix round (2026-12-12)
The check (`work/tp6h/patches/CHECK_6H.md`, 00:41-01:03 UTC: 0 high, 1 medium, 8 low) and Sander's decisions of 01:38 UTC; fixed in `work/tp6h/mdj`
against `work/tp6h/snap_built` (the state of §1-§8): `work/tp6h/patches/P2.patch` (6g as checked to now), `P2_fixes.patch` (this round alone).
- **M1, the halving's landing: DECISIONS Q255** ("measure with a grid first": the CDJ with a beat-gridded track, measured on the gate VM; that
  failed, and Q257 decided it: §10). In this round not changed: a halving in the loop's second half lands at in + 69 (`mdj_dip_shrunk`, `src/mdj_deck.h` l.684-691), so with QUANTIZE and a grid the place
  in the beat moves by up to half a beat (the check's probe: 0.263 beat; SYNC about 8 s to pull it back), where 6g kept it (Q111's in-phase line).
- **L1: Q256** (copy the CDJ): kept; §1 now says what changed against 6g. **Q254**: no CALL keys on his unit (§1, §8).
- **L2**: CALL during PAUSE's VINYL brake (the clock still playing, `ramp_dir` -1) halved the loop; now it calls (`mdj_mem_call` l.615: loop playback
  needs `ramp_dir >= 0`).
- **L3, the halving's pre-fade**: before the hold the track plays on for `MDJ_DIP_PRE` = 18 frames by S(j/44) from j = 43 down, the hold then starting
  from the last of them (at S(26/44) = 0.635). LOOP.md's data: 17 and 19 such frames on the noise (`la/noise.txt`'s N3-N4: the cut passes before the
  87-frame pieces), 25 and 18 on the tone (`la/tone.txt` T8, dips 3 and 9: 112 and 105 frames before the zeros, 87 of them the hold, whose gains fit
  that start): the count varies on the CDJ; 18 about their middle. `mdj_dip_shrunk` arms it (`dip_pre`, `dip_land`); `mdj_deck_render_raw`
  (l.1165-1171) renders it from the clock and then puts the clock on the landing, which is unchanged (Q255; since §10 in phase with QUANTIZE and a grid, Q257): everything after it comes 18 output
  frames (0.4 ms) later than in §1-§8, as in the CDJ's data.
- **L4**: kept (the dip by each output frame's source position). The check's own measure (its probe2): music-like noise within 0.03 % of full scale
  (-65 dB error energy), tones within 0.09 %, full-band white noise at -0.8 dBFS 12.2 % at +8.9 % and 8.1 % at -8.9 % (-28 and -30 dB), tempo 0
  within a step; §2's 1.3 % at +8.9 % was about ten times low; inaudible on music; per tap would cost under 1,000 instructions but a second source path.
- **L5**: the dip's reset at a relocation (l.1155) is pinned: `calldip_test` [18], a hot cue in a halving's pre-fade, its hold, its zeros or the fade-in
  after it (the track from the cue bit for bit at once and on through the old landing: no stale fade-in), a hot loop right after LOOP OUT past the end
  (the regular repeat, no jump).
- **L6**: the sanitizer-options leg (`verify.sh` l.914) matches the unset only in a line's code, before a `#`.
- **L7**: the dip's CPU leg (l.909): "the measure sees the dip" with a margin, at least 300 instructions a period over the hard join.
- **L8, "behind or near"** (LOOP.md): a new end less than N frames ahead of the playhead jumps too (before: the fade-out from mid-curve); N frames or
  more ahead, no jump (the regular fade-out's whole curve); a loop not made shorter never jumps (l.688: its two callers only call it on a shorter
  loop, but with the near trigger an unchanged end within N would have jumped). Against the wrap these near halvings had, the jump's landing (in + 69
  after 115 frames of pre-fade, hold and zeros) puts the track 2 to 46 frames (about 1 ms at most) behind where the wrap had it: the place in the beat kept
  within that (only a halving behind the playhead moved it, by up to half a beat: Q255; since §10 not with QUANTIZE and a grid, Q257).
- **The note**: the hold takes its reciprocal once a render (`mdj_dip_sr`, l.1179), no division a frame. compiler_rt's software division costs the
  ARM926 about 340 instructions: the jump's period at tempo 0 took 41,223 instructions with the division a frame, 11,803 now (the control without a
  jump: 2,127); `__aeabi_uidiv` entered 184 times more than in the control over two jumps before, 12 now (`work/tp6h/scratch/udiv.sh`). A new leg:
  `cpu_bench keylock_deck` events 10 (a 4,000-frame loop set every 0.4 s around the playhead, halved with its end 1,000 frames behind: the jump) and
  11 (its end ahead: no jump), the jump's largest period at tempo 0 at least 2,000 and at most 20,000 instructions over the control's.
- **Fails without it** (each fix reverted on a copy: `work/tp6h/scratch/mut2/mut2.py`, `mut2.txt`): L2, 1 of `calldip_test`'s 55; L3 (the clock on
  the landing at once), 5 and the sim's halving check; L5 (the check's mutant), 5; L8 (behind only), 1; the jump at N frames ahead, 1; no guard, 1;
  the note: the tests pass (the same output), the new leg fails (41,223 against its bound 22,121). L6: on a copy of `verify.sh` with the unset
  commented out, or left only in the line's comment, the old leg passes and the new one fails (`work/tp6h/scratch/l6/l6.txt`). L7: with the dip off
  98,575 against 98,577 a period, the new guard fails by 302 (the old one by 2).
- **Tests and checkers changed (for the next check)**: `tests/calldip_test.c` (55 checks, 46 before: [7] one more; [15]'s halving and CALL checks with
  the pre-fade, through a helper `jump_ok`, and three more: 43 ahead, 44 ahead, a loop not shorter; [18] new, five); `tests/calldip_check.py` (its
  halving check with the pre-fade, still 10 checks); `player/bench/cpu_bench.c` (`keylock_deck` events 10 and 11); `verify.sh`: leg 890 (55 checks,
  its text), 895's text, the dip's cost leg (l.909, `p8m >= p9m + 300`, its texts), the sanitizer-options leg (l.914, the awk), a new leg at the
  end of 6h's (l.915-928, the jump's cost). No leg dropped, no skip added, nothing loosened; the count up.
- **Cost** (`work/tp6h/scratch/cpu.sh`): the dip at +6 % 99,511 instructions a period against the hard join's 98,630, the largest 107,081 (99,223);
  with MASTER TEMPO 226,581 (226,057), largest 278,987 (270,905); the jump (events 10 and 11): at tempo 0 the largest period 11,803 (2,127), at +6 %
  99,201 (99,201), with MASTER TEMPO 269,714 (271,856).
- **The room**, by building (`work/tp6h/scratch/room/measure2.txt`; its client stopped by the usage limit while the build ran on to its end in the
  container, the log put together from its outputs; the images deleted): exit 3 as expected, the v2 image at its pin, the player deterministic, of the
  five binaries only the player differs from 6g's: **the add-on 7,287,620 B, 55,226 B of room** (§5: 55,547), **the player test image 7,282,900 B,
  59,946 B** (60,289); the add-on 88e7b46e..., the player test image 900b102e..., the ARMv5 player 2c07dea7....
- **The gate** (as §7: a fresh copy of the tree, `work/tp6h/scratch/vt2/tree`, and outside it `verify_trim.sh`, the tree's `verify.sh` less §4,
  run by `run_trim.sh` in the build container as root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, a 7 GB tmpfs, nothing else running):
  **2026-12-12 07:24:56 - 08:21:57 UTC, 470 PASS, 21 FAIL, 0 skip** (exit 21; 491 legs: §7's 490 and the new one). **The 21 are §7's 21 by name**
  (their first 120 characters identical to `work/tp6h/scratch/vt/vt.log`'s: 6g's builder's); none new. Passing among the rest: every leg of 6h
  (`calldip_test`'s 55 checks in its four builds, the sim's 10 through the four players, `lockalloc_test --sim` on both sessions, the dip's cost:
  99,511 against 98,630 a period at +6 % and 226,581 against 226,057 with MASTER TEMPO, the sanitizer-options leg, the jump's cost: 11,803 against
  2,127), the library scan and the docs legs. Its images: the v2 image e4af1e2f... (its pin), the add-on 88e7b46e... and the player test image
  900b102e... (the room's build above: reproducible). After the run the tree differs from the copy only in this addendum (a sentence each in L3 and
  L8 above, and this item) and HANDOVER's line of the run; on the final tree the library scan again LIBSCAN CLEAN and `release/check_pins.py`
  PINS CONSISTENT.

## 10. Q257: the halving in phase with QUANTIZE and a beat grid (2026-12-12)
Sander's decision Q257 (11:17 UTC, "In phase now, measure later"), after Q255's measurement failed (`work/cdj_pause/GRID.md`: the emulated CDJ
played the synthetic export but never used its beat grid, and the emulator has no known QUANTIZE key). Built in `work/tp6h/mdj` against
`work/tp6h/snap_fix` (§9's state): `work/tp6h/patches/P3.patch` (6g as checked to now), `P3_fixes.patch` (this step alone).
- **The rule** (`src/mdj_deck.h`: `mdj_dip_shrunk` l.684-692, `MDJ_DIP_PHASE` l.105, `mdj_deck_render_raw` l.1172-1177): a halving whose new end
  lies behind the playhead or less than N frames ahead (LOOP 1/2X, CALL back during loop playback, a smaller BEAT LOOP size), the deck playing
  forwards: **with QUANTIZE on and a beat grid** (`mdj_snap`'s own condition) the jump sounds as before (18 frames on by S(j/44), the last of them
  held and faded over 87, 10 zeros, the fade-in) but lands **in phase**: where the pre-fade ends, the clock goes to where the track will be when the
  fade-in begins (the playhead on at its rate through the 87 hold frames and the 10 zeros), wrapped into the loop as 6g's wrap wrapped it; from the
  fade-in on the deck plays exactly what 6g's in-phase wrap played at that moment. **Without** (QUANTIZE off, or no grid) the CDJ's measured jump,
  in + 69, as §2 and §9. The CDJ with a grid is still not measured (Q257: Sander's reference export from rekordbox later, then measured and
  adjusted in a later test player).
- **Test** (`calldip_test` [19], 7 checks; 62 in all): the check's probe1 case, a 4-beat AUTO LOOP from beat 8 with QUANTIZE and a 128 BPM grid,
  halved at the loop's beat 3.262 by LOOP 1/2X, by a smaller BEAT LOOP size (4 to 2 beats) and by CALL back: the jump frame for frame, the loop
  from in + 26,201, **0.000 beat off a seamless timeline** (§9's build: in + 69), then bit for bit to the end's dip and the regular repeat; the new
  end 43 frames ahead: in + 72; at +6 % the clock where the fade-in begins exactly where a seamless timeline has the track; QUANTIZE off with the
  grid, and QUANTIZE on with no grid: in + 69. The check's own `work/tp6h/check/probe/probe1.c`, compiled unchanged against `snap_fix` and the
  tree (`work/tp6h/scratch/q257/probe1.txt`): LOOP 1/2X and BEAT LOOP 4 to 2 at beat 3.262, -0.264 beat (-123.8 ms) before, **+0.000 beat (+0.0
  ms)** now. The same output in the four builds (host, ASan+UBSan with no report, 32-bit, ARMv5 under qemu).
- **Fails without it** (`work/tp6h/scratch/mut3/mut3.py`, `mut3.txt`): in + 69 always (§9's build), 5 of the 62; in phase always, 5 ([15]'s and
  [19]'s in + 69 checks) and the sim's halving check (QUANTIZE off in that session); in phase where the pre-fade ends (the hold and the zeros
  not played on), 5; QUANTIZE alone (the grid not asked), 1; the grid alone, 1; not wrapped into the loop, 5; the run-on at rate 1.0, 1.
- **Tests and checkers changed (for the next check)**: `tests/calldip_test.c` ([19], its helper `qloop`, the header); `verify.sh` leg 890 (62
  checks, its text) and 895's text (QUANTIZE off in its session). Nothing else.
- **Cost**: in the audio thread one 64-bit multiply and remainder where a halving's pre-fade ends, once a halving; every other path unchanged.
  On the ARM926 as l.915-928 measure it (`cpu_bench keylock_deck` 10 against 11, tempo 0, qemu-arm's exact counts; the tree's events run QUANTIZE
  off with no grid: the in + 69 path): the leg on the tree, the largest period with the jump 11,924 instructions against the control's 2,133 (§9's
  gate: 11,803 against 2,127); on a scratch copy whose bench alone runs the deck with QUANTIZE and a 120 BPM grid when asked
  (`work/tp6h/scratch/cpu6h/cpu6h.sh`, `cpu6h.txt`), **12,135 in phase against 11,922 on in + 69** (the control 2,130 in both): 213 instructions
  more in that one period.
- **The legs it can touch**, run as `verify.sh` runs them (no trimmed gate: the gate VM's development run is next): `work/tp6h/scratch/sel/sel6h.sh`
  on a fresh copy of the tree in the build container as root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, a 7 GB tmpfs: §2, §5-§8, the lockalloc
  legs (l.758-762) and 6g's and 6h's blocks (l.846-929; `cpu_bench_sym.armv5` and `periodmax` built as l.522 and l.545 build them).
  **2026-12-12 11:45:22 - 12:05:42 UTC, 308 PASS, 20 FAIL, 0 skip** (324 legs). **19 of the 20 are the container's known ones by name** (§9's
  gate's 21 less its two §3 legs, the add-on's pin and imgverify); **the 20th, l.859** (the 1 ms reader reads first), reads what the reader_test
  legs l.615, 617 and 619 write, which lie outside the selection: those three and l.859 alone on a fresh copy (`rd6h.sh`, 12:08:49 - 12:09:32
  UTC), 4 PASS (53, 53 and 48 checks). Passing among the rest: every leg of 6h (`calldip_test`'s 62 checks in its four builds, the sim's 10
  through the four players, `lockalloc_test --sim`, the dip's and the jump's cost, the sanitizer-options leg) and every leg of 6g. The copy left
  as found. (A first attempt at 11:26 UTC kept its work directory on the container's disk, filled the host's disk at about 11:40-11:44 UTC and was
  discarded: `sel6h_diskfull.log`.)
- **The room**, by building (`work/tp6h/scratch/room/room3.sh`, `measure3.txt`: `build_measure.sh` on a fresh copy on a tmpfs, 12:10:04 -
  12:13:08 UTC; the images deleted with it): exit 3 as expected, the v2 image at its pin (e4af1e2f...), the player deterministic, of the five
  binaries only the player differs from 6g's: **the add-on 7,287,440 B, 55,406 B of room** (§9: 55,226; 6g: 58,413), **the player test image
  7,282,861 B, 59,985 B** (§9: 59,946; 6g: 63,159); the add-on 66caf02d..., the player test image 6976038a..., the ARMv5 player 8d3780cb....
- On the final tree the library scan LIBSCAN CLEAN and `release/check_pins.py` PINS CONSISTENT.

# Addendum 92 — release A61 (2026-12-13; reviewed: nothing above low; cleared by release run #19)

Sander's decision behind it: DECISIONS Q258 (2026-12-12 19:15 UTC, after test players 6g and 6h "both sounded fine on your unit"; his
answer "Release A61 now": "Build 6g and 6h into the add-on (plus 6h's four small lows): full review, the release run on the test computer,
then you flash A61 once and can drop the stick file; then the public repository gets the update"). This is A61's first step (HANDOVER §7
steps 1, 2 and 4), made in `work/rel61/mdj`: the main tree at commit 783d9ab (DECISIONS Q258-Q259 recorded) with test players 6g and 6h
merged in, every file 6g or 6h changed taken from 6h's final tree (`work/tp6h/snap_fix2`; 6h was built on 6g as checked, so it holds both)
and `HANDOVER.md` merged three ways, so that before this step the tree equalled 6h's but for `HANDOVER.md` and `docs/DECISIONS.md` (main's,
unchanged here). The step's whole change against the main tree: `work/rel61/patches/A61_step1.patch` (`diff -ruN main_base mdj`,
`work/rel61/main_base` the main tree at 783d9ab; outside the tree). Unchanged against A60: the boot path (`firmware/addon/mdj_addon.sh`,
`firmware/instrument/mdj_logger.sh`, `player/boot/*`), the builders, `firmware/sbv2_pack.py`, `firmware/initramfs_rebuild.py`, every other
file of `firmware/`, `player/onbox/*`, `atomics.c` and `atomics_mt.c`, `docs/RELEASES.md` and every pin until the pins (§13: A61's add-on
pinned, v2 unchanged; `release/check_pins.py` PINS CONSISTENT). Its independent review (§8: 0 blocker, 0 high, 0 medium, 2 low, 4 notes) and
its fixes, by DECISIONS Q69 without another review round: §8-§9; the fresh check of those fixes (§8, the fourth item from its end: 0 high, 1
medium, which A60 has too, 2 low) and their fixes: §10; the second check of those (§8, the third item from its end: 0 high, 1 medium, 2 low,
all in A60 too) and their fixes: §11; the third (§8's next-to-last item: 0 high, 0 medium, 4 low, in A60 too or of the tests' strength) and
their fixes: §12; the final check of those (§8's last item: 0 high, 0 medium, 3 low, A60 too or the tests' strength), recorded, not fixed, by
the stopping rule (nothing above low twice running). The pins (§13): the add-on
`f66d3ff705312554585aea3a06324ce88a2d55a848306ac888301a4d1b8b8c5c` (§12's build); the release run is #19.

## 1. What A61 brings, against A60
- **Test player 6g** (Addendum 90; DECISIONS Q199, Q200, Q226, Q241-Q249, W59, W60): the CDJ-2000NXS2's audible pause in CDJ jog mode as
  its own program does it (paused: 908 frames of zero, then the track's 13 CD frames before the pause point over and over with hard seams,
  through the tempo and MASTER TEMPO's stretcher; standing on a cue point: silent; PLAY after 12 frames of zero; CUE's 16-sample fade; the
  paused jog and SEARCH moving the point in half-frame steps; VINYL mode as before) and his six remaining items of Q199/Q200: the main loop's
  lines said under the deck lock written after it, the nudge through a key's wait, PLAY with SYNC onto a re-looped or called loop in phase,
  the heard position with REV and keylock, no phantom first beat, the 1 ms reader reading first. Its fix round (§11: Q246-Q249; on a cue
  point a SEARCH tap starts the stutter and the jog does nothing, CUE in pause sets the cue and stands silent, a fast jog's sound in jumps of
  40 half frames, VINYL back to CDJ mode while paused) and its fresh check's five lows (§12).
- **Test player 6h** (Addendum 91; DECISIONS Q251-Q257, W59): CUE/LOOP CALL as the CDJ (standing silent on the called point, now the cue
  point; a stored loop armed; LOOP 1/2X and 2X while a loop plays; no CALL keys on his unit for now, Q254); the CDJ's loop-repeat dip (every
  repeat of a loop of 93 ms and more: its last 1 ms of the track faded to an exact zero, the next pass's first faded in, before MASTER TEMPO's
  stretcher; the CDJ's jumps at LOOP OUT past the end, a halving behind or near the playhead and SLIP's return); auto-play with AUTO CUE off
  onto an empty or cued deck (Q253); a back cue keeping a loop that starts at the cue point (Q256); with QUANTIZE and a beat grid a halving's
  jump landing in phase (Q257); 6g's last fresh look's three lows; its check's fix round (§9).
- **On the unit only the player changes**: the add-on's members `usr/bin/mdj_player` and `etc/mdj_build.txt` (§4). Both test players ran on
  his unit as `MDJ/mdj_player` (development builds, not cleared; HANDOVER §8): 6g on 2026-12-11 ("seems like everything was right"; no
  dropout) and 6h on 2026-12-12 ("Everything fine"; no dropout), after their gate VM development runs (6g 486 PASS, 0 FAIL, 0 skip,
  2026-12-11 16:19-17:43 UTC; 6h 495 PASS, 0 FAIL, 0 skip, 2026-12-12 12:46-14:10 UTC). A61's player is 6h's with this step's player fixes
  (§2: L-B and L-E; §8: the review's L1, L2 and N1, its fresh check's M1 and L1, its second check's M-a and the stale ramp's class), which have
  not run on a unit.

## 2. 6h's fresh look's four lows, and a fault found with them (2026-12-12)
The fresh look (`work/tp6h/patches/CHECK2_6H.md`, 12:21-12:45 UTC: 0 high, 0 medium, 4 low; the main session's call that day: into the next
round). Each fix has a test that fails without it, run as `verify.sh` runs them: on the host, under ASan+UBSan with leak checks, as 32-bit
and as ARMv5 under qemu (the same output). The mutants (`work/rel61/scratch/mut/muts.py`, `muts.txt`, outside the tree: each fix reverted
or broken on a copy, `calldip_test` built with leg 890's host flags) and, beside them, the fresh look's own 29 mutants of 6h (its
`work/tp6h/check2/scripts/muts.py`, their texts brought to this tree): each that failed 6h's 62 checks fails the 69 now, with as many
failures or more, and m23, which passed, fails (L-D below); m07 (the reset keeping `dip_pre`, which the reset of `dip_hlen` makes
unreachable) and m26 (a division a hold frame: the same output, caught by the CPU leg l.924) pass, as they did; m27 (a test mutant: the
frame after the 115 rendered zeroed before the read) passes now that the frame is rendered after it (L-A). `mdj_deck.h`'s changes edit lines in place: every line number Addendum 91
cites from §9 on holds in A61's tree.
- **L-A** (the test, `tests/calldip_test.c`): [19]'s +6 % case read output frame a + 115, the fade-in's first, before it was rendered (an
  earlier case's frame); now that frame is rendered first, once the clock is read, and the check wants it there (`on == a + 116`). The
  jump's helper (`jump_oz`, `jump_ok` its plain form) refuses unless every frame it reads was rendered (it read up to a + 157 without
  looking). [19]'s beat offset is measured: the first frame after the fade-in as the ramp names it, against a seamless timeline (before:
  computed from the landing expected, 0 by construction; the real landing check was and is `same()` from a + 158). Fails without it: the
  fresh look's m28 (the fade-in's first frame at gain 0) now fails [19]'s +6 % case too (29 of the 69; 22 of 6h's 62, that case passing);
  a case that renders only 100 frames after the key fails (x11). Without the bound that case fails there too (x12), the earlier case's
  frames there being others: the hole was latent, as the fresh look said; the bound closes it whatever the earlier cases leave.
- **L-B** (the player, `src/mdj_deck.h`): a halving pressed while the old loop's own end dip runs (the playhead in its last 44 frames, the
  loop 4,096 frames or longer) stepped the level back up near full for the pre-fade (the fresh look's probe5, 10 frames before the old end:
  0.210 0.182 0.156 0.131 | 0.998 0.994 ... 0.635, then the hold), where 6h before its check's L3 held on at 0.131. LOOP.md (outside the
  tree) has the CDJ's halving fade "multiplied into a fade already running"; the CDJ was not measured in this case. Now `mdj_dip_shrunk`
  keeps the old loop's last frame when the old loop dipped (`dip_oz`, l.240 and l.691: its length against `MDJ_DIP_MIN` as `mdj_dip_loop`
  measures it; 0 when it did not), and the pre-fade (`mdj_deck_render_raw` l.1165-1171) multiplies each frame's S(j/44) by the old dip's
  gain at the frame's source position, S((z - q)/N), and by zero from that last frame on: the old fade ends there at its exact zero, and the
  track past it was never in the old loop. The hold then holds what the pre-fade ended on (zero when the old end fell inside the pre-fade).
  The fresh look's probe5, compiled unchanged against this tree (`work/rel61/scratch/exp/probe5.txt`), now: 10 frames before the old end
  0.210 0.182 0.156 0.131 | 0.108 0.087 0.067 0.050 0.035 0.022 0.012 0.005 0.001 and zero from the old loop's last frame through the hold
  and the 10 zeros, then the fade-in from in + 69; 30 before 0.761 | 0.729 0.695 ... 0.116, then the hold from there; 43 before 0.998 |
  0.992 0.981 ... 0.382; 300 before (the control, no dip to meet) as 6h's, 1.000 | 0.998 ... 0.635. Real time:
  a compare a pre-fade frame; the multiply only where the pre-fade meets the old dip, with one 32-bit division a render there (N's
  reciprocal) and none elsewhere; no allocation, lock, print or system call. **Test**: `calldip_test` [20] (3 checks): halved 10 frames before
  the old end (the frame before the key at S(10/44) of the old dip; the pre-fade's frames by S(j/44) times S((z - f)/44), zero from the old
  loop's last frame on: 106 frames of silence, then the loop from in + 69 faded in); 30 frames before (all 18 inside the old dip, then the hold
  of the last); the level track 1, 10, 30, 43 and 50 frames before the old end at tempo 0, and 10 and 30 at +6 %: the output never rises from
  20 frames before the key to the fade-in (at +6 % by no more than the 16-tap sinc's ripple on a level track, 4 steps: 3 measured). **Fails
  without it**: the fix reverted, 3 of the 69 (x00); the old gain kept past its last frame, 2 (x01); the old end one frame late, 2 (x02); the
  old gain at the pre-fade's first position for all of its frames, 2 (x03); the old dip assumed for a loop too short to dip, 3 (x04).
- **L-C** (the record): Addendum 91 §9 cited `work/tp6h/snap_fix`'s line numbers, which its §10 moved; they are now the final tree's
  (6h's `snap_fix2`, which A61 keeps): M1's `mdj_dip_shrunk` l.679-686 → l.684-691 (not in the fresh look's list), L2's l.612 → l.615,
  L3's render l.1159-1166 → l.1165-1171, L5's reset l.1149 → l.1155, L8's guard l.683 → l.688, the hold's reciprocal l.1168 → l.1179;
  Addendum 91's opening says so.
- **L-D** (coverage): `calldip_test` [21] (2 checks) pins the remainder in the in-phase landing (`to = a + (to - a) % L`, l.1176): a
  128-frame loop halved to 64 with the playhead 20 frames past the new end, QUANTIZE and the 128 BPM grid: the clock runs on 115 frames to
  in + 199, three loop lengths and 7: the loop from in + 7 faded in, then whole 64-frame passes bit for bit, the loop on; the same with
  QUANTIZE off: in + 69 taken into the 64-frame loop the same way (l.690's remainder), in + 5. Fails without it: one length taken off (the
  fresh look's m23, which passed 6h's 62): 1 (the clock left past the loop, which then ended); no wrap (m22): 7; in + 69 not taken into a
  short loop: 1. Through the player (the fresh look: the sim ran with QUANTIZE off, so the in-phase path had only [19]):
  `tests/testdata/sim_halveq.txt` and `calldip_check.py --inphase` (3 checks): QUANTIZE on with the synthetic ANLZ's 128 BPM grid, LOOP IN
  and OUT through the MDJ-900's panel (a one-beat loop on the grid, [41365, 62004), its end ahead of the playhead: the track to its dip, then
  whole passes with the dip), CALL back past its half: LOOP 1/2X, the CDJ's jump landing in phase at in + 3,763 (in + (the playhead + 115 -
  in) mod 10,319; the first frame after the fade-in in + 3,806, where a seamless timeline has the track in the loop), not in + 69, bit for
  bit to the new end's dip, then the regular repeat. Fails without it (a host player built from a copy with one edit,
  `work/rel61/scratch/sim/simmut.sh`, `simmut.txt`): always in + 69, 2 of the 3; no run-on, 2; no pre-fade, 2; no wrap into the loop, 1. Its cost:
  `cpu_bench keylock_deck`'s event 12 (event 10 with QUANTIZE on and a 120 BPM grid; events 10-12 now end with a line counting the halvings
  and the jumps armed to land in phase) and a new leg (§3).
- **L-E, a fault found with L-D's test** (the player): a halving's jump whose fade-in ran past the end of a loop too short to dip (under
  `MDJ_DIP_MIN`, 92.9 ms of the track) stayed armed (`dip_in`): a short loop's wrap did not touch it (only a dipping loop's wrap re-armed it),
  and a fade-in ends only when a render reaches its end, which a loop shorter than the rest of the fade-in never does; so every later pass
  had its frames from the landing to the loop's end faded again by S((i + 1)/44): a dip at the end of each pass where the CDJ's short loops
  join hard (LOOP.md; Addendum 91 §2: "A shorter loop joins hard, as before"), until the loop was left, doubled or the deck relocated.
  Reached with the in-phase landing (QUANTIZE and a grid: Q257, his normal setting) whenever it falls in the last 43 frames of a loop under
  92.9 ms (for a 1/8-beat loop at 128 BPM, 2,584 frames: 43 of its places, 1.7 % of the halvings that jump), and on in + 69 for loops of
  70 to 112 frames. Shown on 6h's code (`work/rel61/scratch/exp/stuck.c`): 6,000 frames halved to 3,000 at in + 5,850 in phase, and 200
  halved to 100 at in + 150 on in + 69: the fade-in still armed 40 periods on, every pass's tail faded. Now a loop's wrap sets the fade-in to
  whether that loop dips (l.1207): a fade-in still running ends at a short loop's wrap, its hard join kept. **Test**: `calldip_test` [22] (2
  checks): those two cases, the fade-in's first 35 and 31 frames up to the loop's end, then every pass bit for bit (5 and 19 of them).
  **Fails without it** (x05): 2 of the 69 (no pass bit for bit). Not in the brief's four: made here because the release would carry it, and
  put to the review with them; it changes no decision (it restores Q252's rule for short loops) and no line of the CDJ's measured jumps.

## 3. The gate's new and changed legs (for the review)
- **Changed**: leg 890 (`calldip_test`: 69 checks, 62 before; its text: [19]'s measured landing and its rendered frame, [20]-[22]); 891 and
  893 (32-bit and ARMv5) unchanged: they compare with the host's output. `tests/calldip_test.c` ([19]'s L-A changes; the helpers `jump_oz`,
  `named`, `at_loop`; [20]-[22]; its header); `tests/calldip_check.py` (`--inphase` and its checks; its default run unchanged: the 10 checks
  on `sim_calldip.txt`, the same output); `player/bench/cpu_bench.c` (event 12; the count line after events 10-12; their halving's period now
  also counts the bench's own tally, a few instructions).
- **New, at the end of the legs, after 6h's** (`verify.sh` l.930-954, so that every line number cited before stays valid): l.934,
  `sim_halveq.txt` through the host, ASan+UBSan and 32-bit players (3 checks each, the audio the same); l.936, the image's ARMv5 player under
  qemu (the same checks, the audio the host's); l.942-954, the in-phase landing's cost: `cpu_bench keylock_deck` 12's largest period at tempo
  0 at least 2,000 and at most 20,000 instructions over the control's (event 11, no jump) and at most 1,000 over event 10's (the same jump on
  in + 69), with the bench's line saying 2 of 2 jumps armed in phase for event 12 and 0 of 2 for event 10.
- `tests/testdata/sim_halveq.txt` is new. No leg dropped, no skip added, no grep, count or bound loosened; the count up (three legs more,
  `calldip_test` 69 from 62).

## 4. The build (HANDOVER §7 step 4)
`release/build_images.sh` on a fresh copy of the tree on a tmpfs in the build container, A60's delivered add-on (`delivery_a60/mdj_addon.gci`,
`f2bc15bc…`, read only) given as the previous one; then the player test image by `verify.sh` §3's line and `firmware/packing_check.py` on it
and on v2 (`work/rel61/scratch/room/build61.sh`, `build61.log`; 2026-12-12 19:49-19:54 UTC; the images deleted after):
- **exit 3**, as expected: the v2 image `e4af1e2f3e9c4b9ff776ab44ee603316a81d496a2d30f41a01d777d81f9b4aaa` byte-identical to its pin; the add-on
  differs from its pin.
- **The add-on** `d1af128e33b71ffae90b444e3508c99fd4c98aceaa76f0ee3f433228166b5636` (not pinned): initramfs gzip 7,287,907 B of 7,342,846,
  **54,939 B of room** (A60's 62,650; 6h's 55,406: this step's fixes cost 467 B), 635 members, differing from A60's in `etc/mdj_build.txt`
  and `usr/bin/mdj_player` only: no header the on-box tools compile changed, and they are A60's byte for byte.
- **The player test image** (NEVER FLASH; packed as the add-on is, `PACKED AS THE ADD-ON`, exit 0; v2 `NOT PACKED AS THE ADD-ON`, exit 1, as
  the leg wants): initramfs gzip 7,283,301 B, **59,545 B to spare**, sha256 `fd9e9c05067dcf87aa77bf1316ab98a5fe3346d29ec47b724e64bf39b80414ef`.
- **The binaries**: `mdj_player.armv5` 465,388 B, `63bdeadbb274783e4e43da2ff70dc3621aed6d8584b7a87a2bfe454587d7b4db`, built twice, identical;
  `mdj_probe.armv5` `47b2f56ba2d6d8950fa9a4aace1f6bbda29fe2b9b0dba7636d1d0f7a9ca870b1` (v2's, unchanged), `mdj_netd.armv5`
  `27cff318c99199f623bc35bae9e51093b32feac6a2b4b4f57353c669fad53009`, `mdj_input_test.armv5`
  `253b70de1b36b98bb344fa10d71ca4389837aab9f935ee7311ec3678e6b539ea`, `mdj_output_test.armv5`
  `8799db643b869452a606022bbe637da2793871e5d966316ff3b6309bf9a653b7`. The copy left as found by the builds.

## 5. CPU (the ARM926: qemu-arm's exact counts, 256-frame periods, `bench/periodmax.c`; the gate's legs, §6)
- **The halving's jump**, `cpu_bench keylock_deck` at tempo 0: the largest period with the jump on in + 69 (event 10) 12,107 instructions
  (6h's gate 11,924: this step's compare a pre-fade frame and the bench's own tally), landing in phase (event 12: QUANTIZE on, a 120 BPM
  grid) 12,321 (the 64-bit remainder: 214 more; 6h's scratch measure 213), the control without a jump (event 11) 2,148 (2,133). At +6 % the
  jump's period hides under the resampler's: 99,222 instructions each for events 10, 11 and 12; with MASTER TEMPO 269,735 (10), 271,883
  (11) and 271,569 (12) (`work/rel61/scratch/cpu/cpu.sh`, `cpu.txt`).
- **L-B's multiply** where a halving's pre-fade meets the old loop's end dip (`work/rel61/scratch/cpu/cpu_lb.sh`, `cpu_lb.txt`: a scratch copy
  of the bench whose event 10, with `LB=1`, halves a 4,410-frame loop, a loop that dips, 10 frames before its end): the jump's period 13,064
  instructions against 12,386 for the same copy's event 10 without it (both with that copy's `getenv` a halving): 678 more, once in such a
  halving (one software division, nine of `mdj_dip_sr`).
- **The dip and the pause**, as the gate measured them: the dip at +6 % 99,520 instructions a period against the hard join's 98,644, with
  MASTER TEMPO 226,578 (226,055), the largest 107,089 and 278,995 (99,242 and 270,924) (6h's gate: 99,511, 98,630, 226,581, 226,057); 6g's
  pause at +6 % 17,052,918 instructions a second against playing's 16,918,896, with MASTER TEMPO 38,982,505 (38,946,846), its largest periods
  99,526 and 255,592.
- L-E costs a byte's store at a loop's wrap.

## 6. The gate
In the build container (the gate container; the gate VM's run comes later), as 6g's and 6h's rounds: a fresh copy of the tree (`cp -a`, on a 7 GB
tmpfs) taken once the code, tests and legs were final, and, outside it, `work/rel61/scratch/vt/verify_trim.sh`, the tree's `verify.sh` less §4
alone (the logger's test needs mknod, which the container refuses; `mk_trim.sh` checks that nothing else differs), run by `run_trim.sh` as
root, `MDJ_DEV=1`, `MDJ_REAL`, the private inputs, its work directory on the tmpfs, nothing else running: **2026-12-12 19:55:22 - 20:52:43
UTC, 473 PASS, 21 FAIL, 0 skip** (exit 21; 494 legs: 6h's 491 and the three new). **The 21 are 6h's 21 by name** (their first 120
characters identical to `work/tp6h/scratch/vt2/vt.log`'s): test player 6d's 19 container failures (`ledproto_test` in its four builds,
TSan's six, `tools/mdj_net.py` end to end, the boot emulator under ash and under dash and the boot soak, `stick_test` and the ARMv5
`hatch_test`/`stick_test`, the unreadable pair file, the two locked-RAM legs), imgverify's "unpacked tree vs cpio read" (the container's
unpack drops two setuid bits) and the add-on pin leg (the candidate's add-on is not A60's); none new. Passing among the rest: every leg of §1
and §8's syscall audit; `lockalloc_test` in its four builds and every sim session through it (6h's `sim_calldip.txt` and
`sim_pause_loadoff.txt` among them); 6g's legs; 6h's (`calldip_test`'s 69 checks on the host, under ASan+UBSan, as 32-bit and as ARMv5, the
same output; `sim_calldip.txt`'s 10 checks through the four players; the dip's and the jump's cost, §5; the sanitizer-options leg); this
step's three (`sim_halveq.txt`'s 3 checks through the host, ASan+UBSan and 32-bit players and the ARMv5 one, the audio the same; the in-phase
landing's cost, §5); the library scan and the docs legs; the copy left as found. Its images: the v2 image `e4af1e2f…` (its pin), the add-on
`d1af128e…` and the player test image `fd9e9c05…`, §4's build's: reproducible. After the run the tree differs from the copy only in
`docs/FINDINGS.md` (this addendum from §2 on), `README.md` (Addendum 92's entry and the build line) and `HANDOVER.md` (§9 items 6, 15 and
16, Appendices A and B); on the final tree `release/check_pins.py` PINS CONSISTENT (A60's pins), the library scan LIBSCAN CLEAN (19 term
and 17 line allowances, each used), `verify.sh` parses and the docs legs' listings are whole.

## 7. Not verified; next
- Anything on a unit: A61's player is 6h's, which ran on his unit, with this step's player fixes (L-B, L-E; after the review also L1, L2
  and N1, after its fresh check M1 and L1, after its second check M-a and the stale ramp's class, §8), which have not run there; each touches only rare cases (a halving pressed in a loop's last millisecond; a halving onto a loop
  under 93 ms whose landing's fade-in crosses its end; a PAUSE right after a halving; a PAUSE during VINYL's start; P moved in pause after
  LOOP OUT).
- The CDJ: L-B's case (a halving pressed during the old end's dip) and L-E's (a jump onto a loop too short to dip) were not measured on its
  program; L-B follows LOOP.md's "multiplied into a fade already running", L-E its rule that short loops join hard.
- A second halving while the first one's hold or zeros are still to come, its landing (in phase) in the new loop's second half, re-arms the
  jump: the level steps back up to the pre-fade's 0.998 (`work/rel61/scratch/exp/double.c`: from the hold's 0.46; out of the zeros it would be
  out of silence), the same class as L-B. On the plain path that is within 2.6 ms of the first (115 frames). With MASTER TEMPO the window is
  longer: the stretcher draws its input ahead, so a jump's state stays armed 2 to 11 periods after the key, up to about 64 ms (corrected
  after the release's review, its N2 and probe3: §8). Two halvings that close are unlikely by hand on the MDJ-900 (SHIFT + LOOP IN twice, or
  a BEAT LOOP size twice); noted, not changed (6h's code as it was).
- The gate VM's run of this tree: the container cannot pass its 19 legs (§6); the release run comes after the review.
- Next, in this order (HANDOVER §7): the release's full review (Q69: the gate's checkers changed, `verify.sh`, `calldip_test.c`,
  `calldip_check.py`, `cpu_bench.c`, and the add-on's player; no boot-path file changed, so Q70's second opinion and note are not due), its
  lows fixed and recorded; the pins (step 5: the add-on as built from the reviewed tree, §4's `d1af128e…` if no byte of the player moves);
  the release run on the gate VM through the lock (#19); the finish; then Sander flashes A61 by BRINGUP §5 and deletes `MDJ/mdj_player` from
  his stick; then the public repository's update (Q258).

## 8. The independent review (2026-12-12; `work/rel61/patches/REVIEW_A61.md`, its probes and candidate fixes in `work/rel61/review/`)
A fresh reviewer, `release/REVIEW_PROMPT.md` filled in, read the whole step (`work/rel61/snap_step1`, equal to the tree of §1-§7) against the
main tree: **0 blocker, 0 high, 0 medium, 2 low, 4 notes**. Verified there: only the documents, the READMEs, `HANDOVER.md`, five `player/src`
files, tests, `cpu_bench.c` and `verify.sh` changed; no file of `firmware/`, `release/`, `player/boot/`, `player/onbox/` or `atomics*.c`; the
on-box tools' headers unchanged; no new file write; BRICK AUDIT PASSED; PINS CONSISTENT; the build redone from that snapshot against A60's
add-on equal to §4's, byte for byte; §5's counts; on the ARMv5 player the real-time paths (the audio thread, `app_audio_step`, `app_out_lead`,
`mdj_stut_loop`, `mdj_dip_apply`, `mdj_deck_render_raw`) calling only compiler-rt's pure division helpers, the clock's render, the window's
check and memset/memcpy (no lock, allocation or system call); ASan+UBSan clean without `-fwrapv`; the tests in their builds; the new legs
strict (exit codes, exact PASSED lines, ok counts; `need` only for a missing qemu or bench, a FAIL in a release run); the behaviour against
REPORT.md, MORE.md, LOOP.md, CALL.md and Q241-Q257 as designed; §2's line numbers. By DECISIONS Q69 (nothing above low) its findings are fixed
and recorded without another review round; a changed test or checker gets one fresh agent's check (§9, next).
- **L1** (low): a PAUSE in CDJ mode kept an unfinished jump armed (a halving's, the first repeat's after LOOP OUT, SLIP's return's: only the
  render loop drops one, l.1164, and a paused CDJ deck never gets there: the stutter fills its block, l.1157), and the next PLAY played it: 12
  zeros, the rest of the pre-fade from P, the 88-frame hold, 10 zeros, then in + 69 (or the in-phase landing) instead of the track from P;
  with MASTER TEMPO also where P (the frame heard) lies inside the new loop. The window: about one period on the plain path, 2 to 11 periods
  (up to about 64 ms) with MASTER TEMPO, the stretcher drawing ahead; stale for the whole pause (its probe2: after PLAY 0.00 0.00 0.99 0.87
  0.67 ... 0.07; probe4: with MASTER TEMPO a dip 56 frames after PLAY, 6 of 6). **Fixed** as the reviewer tested it (its `scripts/fix1.py`),
  on the reset's line before l.1157 (l.1155: no line number moves): a deck that does not play drops a jump not finished, as the render loop
  does in VINYL mode (its P1b), `if(!was_playing&&!force) d->dip_hlen=d->dip_hold=d->dip_zero=d->dip_pre=d->dip_in=0;` — and, beyond the
  tested form, a fade-in still to end (`dip_in`): the same staleness, found here (`work/rel61/scratch/step2/fadein.c`): a jump's in-phase
  landing, PAUSE 10 frames into its fade-in, one SEARCH tap back (P 284 frames before the landing), PLAY: the sound fell to 24 of 16,000 at
  the old landing; with it dropped, nothing under the level. **Test**: `calldip_test` [23] (3 checks): PAUSE right after a halving whose end
  lies 1,000 frames behind (the jump armed), 1 s of the stutter: dropped; PLAY: 12 zeros, then the track from P (in + 3000) taken into the
  2,000-frame loop, in + 1000, bit for bit, and the next pass; with MASTER TEMPO at six playheads (each with the jump still to come a period
  after the key): dropped, and from PLAY's first frame at the level on nothing under half of it; the fade-in case: dropped, the track bit for
  bit from P through the old landing. **Fails without it** (`work/rel61/scratch/step2/muts2.py`, `muts2.txt`): the drop taken out, 3 of the 76
  (x38); dropped only in VINYL mode (CDJ mode as before), 3 (x39); the hold and zeros dropped but the pre-fade kept, 3 (x40); the fade-in kept
  (the form the review tested), 1 (x41). The review's probes again (`work/rel61/scratch/step2/probes.sh`): probe1's P1 the track from in + 1001
  on after PLAY; probe2 12 zeros then 1.00; probe4 no dip, 6 of 6.
- **L2** (low): a PAUSE during VINYL's start ramp (START TIME set) reversed the start into a brake and returned before setting the pause state
  (l.435; the start's renders had cleared `stut` and `stut_cue`, l.1069), so the deck braked to a stop in neither stopped state (the track's
  end's): inaudible in VINYL mode, but switched to CDJ mode while paused it stayed silent instead of 1,300 zeros and the stutter
  (`mdj_vinyl_set` tests `stut`), and CUE previewed while held instead of Q248's set-and-stand; a SEARCH tap or the jog put it right (its
  probe1 P5: 0 frames of sound in 100 periods against the control's 24,300). **Fixed** as the reviewer tested it (`scripts/fix2.py`), in place
  on l.435: when the reversal turns a start into a brake, PAUSE's own pause state is set, as l.444 sets it. **Test**: [24] (2 checks): PLAY
  with a 1 s start, PAUSE 20 periods into it: the brake, paused the CDJ's way, braked to a stop; VINYL off while paused: 1,300 zeros, then the
  stutter (24,300 frames of sound in 100 periods); CUE there sets the cue at P and stands silent, pressed or let go. **Fails without it**: 2
  (x42). Leaving `stut_cue` as it was (x43) passed [24], and this record called it equivalent ("a start always begins with it cleared"):
  wrong, as the fresh check of these fixes found (its L2, below). A start can run with `stut_cue` set: PLAY from SLIP PAUSE (l.431-434)
  starts VINYL's start without clearing it (set by a CUE preview there), and before the check's M1 was fixed a back cue during a start left
  the start running on the cue; a PAUSE before the next render then left `stut` and `stut_cue` both set, which l.235's comment says never
  happens (a CDJ SEARCH tap then kept P where the fix steps it). PLAY's own clear is on l.449. Since the third step `calldip_test` [28] pins
  that half of the fix (x43 fails it: §10).
- **N1** (note): LOOP OUT's first-repeat jump (`dip_first`, set by LOOP OUT on a paused deck when the end is at or behind P, l.718) survived P
  moving while paused (`mdj_stut_move`), so with P moved back into the loop the first wrap after PLAY was that jump (a 43-frame hold of the
  end's zero, 2 zeros, in + 33) instead of the regular repeat (its probe2 P2); about 1 ms; LOOP OUT in pause not measured on the CDJ.
  **Fixed**, in place on l.326: `mdj_stut_move` takes the jump back when P now lies inside the loop (`mdj_loop_out`'s own test again); with P
  still at or past the end it stays, so PLAY there does as it does without the move (12 zeros, the jump's 45 frames of silence, the loop from
  in + the overshoot + 33 faded in: PLAY straight after LOOP OUT in pause, unchanged). The review's simpler form, clearing it at any move,
  would make that second case a full-level start at in + the overshoot after the 12 zeros, unlike the case without a move: not taken.
  **Test**: [25] (2 checks): LOOP OUT in pause at P, 10 SEARCH taps back (P in + 7300 of a 10,240-frame loop): the jump no longer armed; PLAY:
  12 zeros, the track from P to the end's dip, then the regular repeat (the pass from the in-point faded in); 2 taps on past the end: the jump
  still armed, PLAY: 12 + 43 + 2 zeros, the loop from in + the overshoot + 33 faded in. **Fails without it**: 1 (x44); cleared at any move: 1
  (x45, the second case).
- **N2** (note): §7's window for a second halving held on the plain path only; with MASTER TEMPO a jump's state stays armed up to about 64 ms
  (its probe3). §7 corrected. L1's fix drops that state at a pause; the second halving's re-arm itself is unchanged (§7).
- **N3** (note): over an old loop too short to dip, a halving's pre-fade still plays up to 17 frames past the old end (gains S(26..43/44)):
  L-B zeroes from the old end only when the old loop dipped. **Recorded, not changed**: a short loop has no end dip to carry the pre-fade down
  to zero, so zeroing there would cut in one frame from up to S(34/44) = 0.87 of the level to zero, a click, where the sound now runs on
  continuously (the review's own words: "continuous: cosmetic") for at most 0.4 ms of the track just past the old end; the CDJ's pre-fade at
  a short loop's end was not measured.
- **N4** (note): with `audio_rewind=1` (off by default) the CUE and back cue's 16-frame fade starts from `last_out`, a frame the rewind threw
  away: no worse than the hard cut before test player 6g. **Recorded, not changed.**
- **The fresh check of these fixes** (DECISIONS Q69; `work/rel61/patches/CHECK_A61.md`, 22:58-23:15 UTC; its probes and the fix it tested in
  `work/rel61/check/`): **0 high, 1 medium, 2 low**. Verified there: the three changes (integer compares and stores; no call, allocation,
  lock, print or system call); L1's drop right for SLIP's return, MASTER TEMPO, VINYL, a scratch's hold, a SEARCH scan and the frame search;
  N1 complete (SEARCH taps and the paused jog go through `mdj_stut_move`, a paused VINYL deck's render clears `dip_first` itself); the test's
  76 checks in its four builds, step 1's deck failing 6; the mutants; leg 890 wanting exactly 76; the build equal to §9's.
  - **M1** (medium; **in A60 too**, not a regression of this release): a back cue during VINYL's start or its brake left the ramp running on
    the stopped deck (`mdj_cue_press` l.472 stops the deck without ending it; CALL ends it, l.622), and a stopped deck's render moves a ramp
    only 64 frames a period (l.1146, l.1161), so a 1 s start stopped by CUE after 0.12 s ran on for about 3.5 s at 256-frame periods, and
    every PLAY meanwhile went into l.435, turned the ramp round and returned without starting the deck (its probe_a60.c, on A60's tree and on
    this one alike: three PLAYs, no sound from any, after a start and after a brake). On the unit: an MDJ-900 in VINYL mode with START or STOP
    TIME above its byte 11 (`mdj_knob.h`). No test covered it. **Fixed** in place on l.472 as the check tested it (its `mut/rootfix`): the back
    cue ends the ramp as CALL does (`d->ramp_dir=0; d->ramp_q16=65536;`). The CDJ's own behaviour for CUE during a start or a brake was not
    measured. **Test**: `calldip_test` [26] (2 checks): a 1 s start and a 1 s brake, a back cue 20 periods into each: standing on the cue,
    silent, the ramp ended; PLAY: VINYL's start at once, sound from its first period (5,120 frames in 20 periods). **Fails without it**: 2
    (x46).
  - **L1** (low, new in the second step): L2's fix fired inside M1's state too: l.435 tested `ramp_dir < 0` but not `clk.playing`, so M1's
    swallowed PLAY on a deck standing on its cue set the CDJ's pause state there (VINYL off then gave 1,300 zeros and the stutter at the cue,
    a CDJ SEARCH tap moved P). M1's fix removes that path; another remains, found here (`work/rel61/scratch/step3/endramp.c`): the track's end
    during VINYL's start or brake stops the clock (`mdj_engine.h` l.188) and leaves the ramp on the stopped deck, and PLAY there turned it into
    a brake and paused the deck the CDJ's way at the track's end, which l.236's comment makes neither stopped state. **Fixed**: L2's change on
    l.435 fires only on a playing deck (`ramp_dir < 0 && clk.playing`), as the check proposed for that case. **Test**: [27] (1 check): PLAY
    0.25 s before the end with a 2 s start, the end reached during it; PLAY there turns the ramp (as before) and sets no pause. **Fails without
    it**: 1 (x47). A stale ramp at the track's end was otherwise as before (A60 too): PLAY there turned it (the deck stayed at the end), and a
    hot cue pressed while it runs plays with it, as a hot cue pressed during a brake does (the brake goes on: a VINYL behaviour not measured on
    the CDJ). Recorded then, not changed; since the fourth step PLAY drops any ramp on a stopped deck (the second check, next item), which
    makes this guard redundant (kept; x47 passes since). The hot cue still played with the ramp until the fifth step, which ends it where the
    deck stops (the third check's L-3, below; §12).
  - **L2** (low, the record): x43 is not equivalent, and the sentence above was wrong (corrected in L2's bullet above). **Fixed**: [28] (1
    check): VINYL with SLIP and a 1 s start: SLIP PAUSE, CUE previewed and let go (standing on the cue), PLAY (VINYL's start, `stut_cue` still
    set), PAUSE before a render: paused the CDJ's way with `stut_cue` cleared; VINYL off, a SEARCH tap back moves P one step, 294 frames. x43
    fails it (1).
- **The second check of these fixes** (DECISIONS Q69, a medium's fix; `work/rel61/patches/CHECK2_A61.md`, 2026-12-13 00:31-00:46 UTC; its
  probe `work/rel61/check2/probe/stale.c` and the fixes it tested, `fixA.patch`, `fixB.patch`, `cdt27.patch`): **0 high, 1 medium, 2 low**,
  the medium and the paths of the first low **in A60 too** (no regression of this release). Verified there: the third step's two lines; in CDJ
  mode no ramp ever runs (every one is VINYL's; VINYL off ends them); `ramp_q16` read only while a ramp runs; the guard touching stale ramps
  only; the tests, mutants and builds as §10.
  - **M-a** (medium, A60 too): the CUE preview's end left VINYL's start running on the stopped deck, and PLAY did nothing: M1's symptom by
    another path. A let-go during a CUE preview (the deck playing, CUE held: l.821, `mdj_vinyl_let_go`, `mdj_vinyl_start`) starts VINYL's
    start; letting CUE go (`mdj_cue_release`, l.476, "as a back cue") stopped the deck without ending it, and every PLAY went into l.435,
    turned it and returned. On the unit: VINYL, a START time, VINYL SPEED ADJUST in mode 0 or 2, the platter let go still or slow (after a
    resting hand with a STOP time, or a scratch's end), CUE released within the start time; meanwhile Pro DJ Link reported the deck playing
    and LOAD LOCK refused a load (its probe [A], [E], [F]: PLAY moved the deck 0.0 ms in 300 ms, presses every 100 ms for 20 s never started
    it, the same on A60's tree). **Fixed** (its `fixA.patch`), in place on l.476: the preview's end ends the ramp as the back cue does.
  - **L-a** (low, A60 too): more paths left a ramp on a stopped deck: (1) the track's end (`mdj_engine.h` l.188), the stale ramp surviving a
    TRACK SEARCH back or any search (its probe [D]: PLAY at 10 s dead; the L1 item above understated it); (2) a backspin's coast ending in the
    1 ms read between a back cue or CALL and the next render (l.917, `mdj_coast_check` l.780, `mdj_vinyl_start`: 2 of its 40 one-millisecond
    offsets); (3) by reading, the app's "USB REMOVED: PAUSED" stop (`mdj_player.c`), which stops the clock and leaves a ramp. **Fixed as a
    class** (its `fixB.patch`), in place on l.435 before the turn-round: a ramp on a stopped deck is stale, whatever stopped it, and PLAY drops
    it and starts the deck as from any pause (VINYL's start from 0); a brake on a deck still playing keeps l.435's turn-round (PLAY during a
    brake spins back up, as before). This covers M-a too, and the third step's guard becomes redundant. It closed the class at PLAY only:
    until PLAY the stale ramp was still read (a hot cue, a CUE press, LOAD LOCK, Pro DJ Link, the sync, `mdj_deck_still`: the third check's
    L-3, below); since the fifth step every stop ends its ramp and the render ends any left, fixB the net (§12).
  - **L-b** (low, test strength): [27] tested the guard only with the end's flag set at PLAY, where the main loop clears it first
    (`mdj_player.c`): a guard keyed on the flag passed all 80. **Fixed**: [27] rewritten for the class's rule, the flag cleared before PLAY
    as the main loop clears it (its `cdt27.patch`'s point).
  - **Tests**: [27] rewritten (3 checks: the track's end during a 2 s start, the flag cleared: PLAY starts the deck, VINYL's start from 0, no
    pause; the end, then a search back to 10 s: PLAY starts there, sound from its first period; a start stopped by the app's USB-removed stop,
    `clk.playing=0` as `mdj_player.c` writes it: PLAY starts), [29] (2 checks: a CUE preview, a hand resting on the platter 1.2 s, the touch's
    brake stopping it, the let-go starting VINYL's start from the stop, CUE let go: back on the cue with the start ended; PLAY starts at once,
    also with MASTER TEMPO), [30] (2 checks: a backspin's coast under way, a back cue or CALL, then the reader's coast check before any render,
    `mdj_coast_check(d,1)` as the 1 ms read calls it with the counter standing: VINYL's start on the stopped deck; PLAY starts at once): the
    coast race made deterministic by calling the read directly. Path (3) was pinned by [27]'s third check (the app's store as it then was),
    not through the sim; since the fifth step the store ends the ramp itself, and [27] keeps the bare store for the net's cases (§12). **Fails
    without it** (`work/rel61/scratch/step4/muts4.py`, `muts4.txt`): fixB taken out, 5 of the 86 (x48: [27] and [30]); fixB keyed on the end's
    flag, 5 (x49); fixA taken out, 2 (x50: [29]'s ramp ended at the release); both, 7 (x51); against the third step's deck 7 (`t4.sh`). The
    guard taken out (x47) now passes: redundant behind fixB, kept.
- **The third check of these fixes** (DECISIONS Q69, a medium's fix; `work/rel61/patches/CHECK3_A61.md`, 2026-12-13 02:01-02:18 UTC; its
  probes `work/rel61/check3/probe/p.c`, `endplay.c`, `mt.c`): **0 high, 0 medium, 4 low**, in A60 too or of the tests' strength, none a
  regression. Verified there: the fourth step's two lines correct and minimal; no ramp that should be kept lost (every ramp starts with the
  deck playing; on a stopped deck only the coast race made one; SLIP PAUSE l.431, a held CUE l.425 and a coast l.424 return before fixB; a
  hand on a stopped deck makes none; in CDJ mode none runs); the guard (x47) redundant behind fixB; the tests (86) in their four builds, the
  third step's deck failing 7; the mutants as recorded; the build equal to §11's.
  - **L-1** (low, the tests' strength): the brake half of fixB was not pinned: y60 (fixB dropping a stale start only) passed all 86, while a
    stale brake is real: its P1, PAUSE with a 1 s brake 0.25 s before the track's end, the end reached in the brake, the flag cleared, PLAY at
    the end and after a search back to 10 s; its P2, the app's USB stop during a 1 s brake, then PLAY. **Fixed**: [27] gains both (§12); y60
    fails it.
  - **L-2** (low, the tests' strength): fixB's "PLAY starts the deck as from any pause" was half pinned: y67 (fixB starting VINYL's start
    itself and returning, PLAY's own branch skipped) passed all 86; it differs on a called point (its P3: CALL during a coast, the coast's end
    read first, PLAY plays bit for bit from the called point 40,000 with no VINYL start, CALL.md §6; y67 runs VINYL's start there). [30]'s
    CALL case only counted the sound. **Fixed**: [30] checks the CALL case's output bit for bit, and a start left on a called point is dropped
    at PLAY with no VINYL start, bit for bit (§12); y67 fails it.
  - **L-3** (low, A60 too; the record): the class was closed only at PLAY (and the preview's end). Until PLAY a stale ramp from the track's
    end, the coast race or the USB stop was still read: by a hot cue (`mdj_hot_press` sets the deck playing and leaves the ramp; its P5: a
    stale brake made a hot cue play 38,720 of 51,200 frames slowing down, then stop), by a CUE press (P6: the preview braked to a stop, and
    letting CUE go did not return to the cue, 0 frames after), by LOAD LOCK (`mdj_player.c` l.818, "PAUSE FIRST"), Pro DJ Link (l.1077) for a
    stale start, the sync master's logic (l.1210, l.1257) and `mdj_deck_still` (l.300). It lasted until PLAY or until the ramp ran out (a
    64-frame step a 256-frame render: four times its remaining time; 4.00 s after a 1 s start, its `endplay.c`), and PLAY at the track's end
    with a START time made a new one (A60 the same), so a PAUSE as LOAD LOCK asks did not release the load. This section recorded only the hot
    cue (L1's item above), and §11's "The rule now" read as if the class were closed. **Fixed at the source** (§12): the render ends a ramp on
    any stopped deck (l.1233) but in SLIP PAUSE, whose PLAY reads the brake (l.431-433); `mdj_coast_check` on a stopped deck quits the coast
    without a start (l.778); the app's USB stop ends the ramp with the deck but in SLIP PAUSE (`mdj_player.c` l.2303, l.2634); fixB stays at
    PLAY as the net. L1's item, L-a's and §11 corrected.
  - **L-4** (low, A60 too; theoretical): a back cue (l.472), CALL (l.622) or the preview's end (l.476) during a coast, then PLAY before the
    next render: the coast still on (the render quits it, l.1071) made l.426 take that PLAY as PAUSE during a coast; the deck stayed stopped,
    the CDJ's pause state replacing the cue state (its P7: 0 frames). A window of at most a period. **Fixed**: the three end a coast with the
    deck by `mdj_plat_quit(d,0)`, as the render does (declared ahead on l.424); this also removes L-a (2)'s race at its source.
- **The final check of these fixes** (DECISIONS Q69, the changed tests' fresh check; `work/rel61/patches/CHECK4_A61.md`, 2026-12-13
  04:03-04:19 UTC; its probes `work/rel61/check4/probe/p.c`, `q.c`, `k.c`, `c.c` and 23 mutant decks): **0 high, 0 medium, 3 low**, A60 too or
  the tests' strength, none a regression; the fifth step's code correct and minimal, its changed tests sound. Verified there: every line of
  the fifth step, every place that stops the deck and every reader of a ramp (only l.432 reads one on a stopped deck; every ramp starts with
  the deck playing, so none that must be kept is lost); probes off the tests' paths (a start's first render at REV's hold and at pitch 0;
  MASTER TEMPO's PLAY at the track's end with a 1 s start, and its 1 s brake into the end then a hot cue: 51,200 of 51,200 frames at rate 1.0,
  the fourth step 31,755); no ramp in CDJ mode; real time (the render's line integers only; the l.778 guard on the reader's thread;
  `mdj_kl_reset` a 1 KB memset); the tests 100 of 100 in their four builds, against the fourth step's deck 13 failing as named, [26]'s
  strengthening needed; the build as §12's. **By the stopping rule** (nothing above low twice running; the main session's call, 2026-12-13
  about 04:25 UTC) **the three are recorded, not fixed in A61**:
  - **L-1** (A60 too; recorded, not fixed in A61): the SLIP PAUSE exception (§12) leaves L-3's class open inside SLIP PAUSE. A brake kept on a
    stopped deck there (a hot cue let go in it, l.490; a loop left in it, l.728; the track's end or the USB stop in it) still reaches a hot
    cue, which plays braking (its p.c case 3: the end during SLIP PAUSE's 1 s brake, a hot cue held 100 periods gives 25,600 frames of sound
    covering 8,937 source frames), LOAD LOCK (`mdj_player.c` l.818) and the sync's logic (l.1210, l.1257), until the brake runs out at a
    quarter of its rate (q.c: a hot cue pressed and let go 20 periods into a 1 s brake keeps LOAD LOCK busy 3.49 s, against 0.89 s). The
    exception also keeps a VINYL start that nothing in SLIP PAUSE reads (k.c: 0.87 s; LOAD LOCK busy; Pro DJ Link, l.1077, counts the deck
    moving). The fourth step and A60 the same (A60's `mdj_hot_release`, `main_base` `mdj_deck.h` l.374). Its option, not taken: the exception
    for a brake only (`!(d->slip_paused&&d->ramp_dir<0)`, passing all 100 and ending k.c's start).
  - **L-2** (the tests' strength; recorded): [33] pins the exception from one side only: broadened to `!d->slipping` it passes all 100, though
    the difference is observable (its p.c case 6: SLIP and VINYL, a 2 s start, a slip hot cue held into the track's end: this tree ends the
    start, LOAD LOCK free; broadened, it stays until the pad is let go). Its option, not taken: that case in [33] or [27].
  - **L-3** (theoretical; A60 too; recorded): L-4's class remains at stops that are no key handler (the track's end inside a render, the USB
    stop, SLIP PAUSE's pad release l.490, a loop left in SLIP PAUSE l.728): a PLAY before the next render's l.1071 or the reader's next read
    (which quits the coast at l.778 since the fifth step) is taken as PAUSE at l.426, fixB not reached (its c.c case A: SLIP PAUSE, the pad
    let go during a coast, PLAY at once: the deck stays in SLIP PAUSE, 0 frames in 20 periods; the fourth step the same). A window of about a
    millisecond.

## 9. The review's fixes: the proofs, the build, the gate (2026-12-12)
- The three fixes edit lines in place (`src/mdj_deck.h` l.326, l.435, l.1155-1156): every line number of Addendum 91, of §2 above and of
  the review holds.
- **The test**: `calldip_test` 76 checks (69 before: [23] 3, [24] 2, [25] 2), on the host, under ASan+UBSan with leak checks, as 32-bit and as
  ARMv5 under qemu, the same output (legs 890, 891 and 893, below; before the gate, 6g's, 6h's and A61's blocks with the lockalloc legs on a
  fresh copy, `work/rel61/scratch/step2/sel61c.sh`, `sel61c.log`: every leg passing but l.857-859, which read §5's outputs outside that
  selection). Against step 1's deck (`snap_step1`) 6 of the 76 fail (`t2.sh`): the six checks of the fixes; [25]'s second case, the jump
  kept past the end, passes there too (it pins what stays). The mutants: §8, and step 1's 38 again, their texts brought to the tree (the
  reset's line now carries L1's drop), each failing as in §2 or more, m07, m26 and m27 passing as there (`muts2.txt`).
- **Changed tests and checkers**: `tests/calldip_test.c` ([23]-[25] and its header); `verify.sh` leg 890 (76 checks, 69 before; its text).
  Nothing else in a test, checker or leg.
- **The build** (`work/rel61/scratch/step2/build61b.sh`, `build61b.log`; as §4: a fresh copy on a tmpfs, A60's delivered add-on the previous
  one; 21:52-21:58 UTC; the images deleted after): `build_images.sh` exit 3, as expected; v2 `e4af1e2f…` byte-identical to its pin; **the add-on
  `920e087cb7dc253b1672e18b2414c9b2adc97aa6cee28bfccd6a2071fadbdc65`** (not pinned), initramfs gzip 7,288,024 B, **54,822 B of room** (§4:
  54,939; the fixes 117 B), 635 members, differing from A60's in `etc/mdj_build.txt` and `usr/bin/mdj_player` only (the on-box tools A60's);
  the player test image `12e11a4203b56fb36b99880ca7324f36b868b98f138ae2970a3c86632aeabf16`, 7,283,327 B, **59,519 B to spare**, PACKED AS THE
  ADD-ON (v2 NOT PACKED AS THE ADD-ON, as the leg wants); `mdj_player.armv5` `890adc0d3e535f2ef27937a6dabc09526acf9c740a27bb074ce6f4d80db8065e`,
  465,476 B (88 more), built twice, identical; `mdj_probe`, `mdj_netd`, `mdj_input_test` and `mdj_output_test` as §4's.
- **The gate** (as §6: `work/rel61/scratch/step2/vt/`, a fresh copy of the tree once the code, tests and legs were final, the trimmed script
  outside it, the build container, root, `MDJ_DEV=1`, `MDJ_REAL`, a 7 GB tmpfs, nothing else running): **2026-12-12 21:58:27 - 22:55:50 UTC, 474
  PASS, 20 FAIL, 0 skip** (exit 20; 494 legs). **The 20 are among 6h's 21 by name** (their first 120 characters), none new; the 21st, TSan's
  claim-word leg (Addendum 58 review F17), one of the container's ThreadSanitizer failures, passed this time by chance, as TSan's Addendum 55
  leg once did in 6g's runs. Passing among the rest: `calldip_test`'s 76 checks on the host, under ASan+UBSan, as 32-bit and as ARMv5, the same
  output; 6g's pause legs and 6h's sims through the four players; `lockalloc_test` in its four builds and every sim session through it;
  this step's three legs; the library scan and the docs legs; the copy left as found. Its images are this build's: v2 `e4af1e2f…`, the add-on
  `920e087c…`, the player test image `12e11a42…`: reproducible. The CPU legs: the halving's jump at tempo 0 12,113 instructions in its largest
  period on in + 69, 12,327 in phase, 2,152 for the control (§5: 12,107, 12,321, 2,148: L1's test a render); the dip at +6 % 99,526 a period
  against the hard join's 98,649, with MASTER TEMPO 226,578 (226,055); 6g's pause at +6 % 17,054,641 instructions a second against
  playing's 16,919,757, with MASTER TEMPO 38,982,677 (38,947,018). After the run the tree differs from the copy only in this addendum's §9;
  on the final tree `release/check_pins.py` PINS CONSISTENT (A60's pins), the library scan LIBSCAN CLEAN, `verify.sh` parses, and the docs
  legs' listings are whole.
- **Next** (then): a fresh agent's check of the changed test and leg (DECISIONS Q69: `calldip_test.c` [23]-[25], leg 890): done, §8's last
  item; its fixes §10.

## 10. The fresh check's fixes: the proofs, the build, the gate (2026-12-12)
- Both fixes edit lines in place (`src/mdj_deck.h` l.435 and l.472): every line number cited in this addendum, in Addendum 91 and in the
  review and the check holds.
- **The test**: `calldip_test` 80 checks (76 before: [26] 2, [27] 1, [28] 1), on the host, under ASan+UBSan with leak checks, as 32-bit and as
  ARMv5 under qemu, the same output (legs 890, 891 and 893 in the gate below; before it 6g's, 6h's and A61's blocks with the lockalloc legs on a
  fresh copy, `work/rel61/scratch/step3/sel61d.sh`, `sel61d.log`: every leg passing but l.857-859, which read §5's outputs outside that
  selection). Against the second step's deck (`snap_step2`) 3 of the 80 fail (`t3.sh`): [26]'s two and [27]; [28] passes there (it pins the
  second step's own fix). The fresh check's probe_a60.c on this tree: after the back cue in a start and in a brake the ramp is ended, and the
  next PLAY starts VINYL's start with sound from its first period (5,120 frames in 20 periods; before, none from three PLAYs). The mutants
  (`work/rel61/scratch/step3/muts3.py`, `muts3.txt`): every one of §2's, §8's and these failing as before or more, x43 failing now (1: [28]),
  the back cue's fix taken out 2 (x46), the playing guard taken out 1 (x47); the known equal-output ones (m07, m26, m27) passing as before.
- **Changed tests and checkers**: `tests/calldip_test.c` ([26]-[28] and its header); `verify.sh` leg 890 (80 checks, 76 before; its text).
  Nothing else in a test, checker or leg.
- **The build** (`work/rel61/scratch/step3/build61c.sh`, `build61c.log`; as §4: a fresh copy on a tmpfs, A60's delivered add-on the previous
  one; 23:25-23:31 UTC; the images deleted after): `build_images.sh` exit 3, as expected; v2 `e4af1e2f…` byte-identical to its pin; **the
  add-on `6368d91bb0bc07357b4d69bdaa24dd4d1ae81f85197091f65eac47bd9da73825`** (not pinned), initramfs gzip 7,288,041 B, **54,805 B of room**
  (§9: 54,822), 635 members, differing from A60's in `etc/mdj_build.txt` and `usr/bin/mdj_player` only (the on-box tools A60's); the player
  test image `c5ef783a6ff6fe88ea7a5d78f7578d2d74aaa774652926d96de522b740b0a425`, 7,283,305 B, **59,541 B to spare**, PACKED AS THE ADD-ON (v2
  NOT PACKED AS THE ADD-ON, as the leg wants); `mdj_player.armv5` `b415be2e60a461d6b23010d32372436ba6c4df5f196e1c288e17214c42809f82`, 465,508
  B (32 more), built twice, identical; `mdj_probe`, `mdj_netd`, `mdj_input_test` and `mdj_output_test` as §4's. The copy left as found.
- **The gate** (as §6 and §9: `work/rel61/scratch/step3/vt/`, a fresh copy of the tree once the code, tests and legs were final, the trimmed
  script outside it, the build container, root, `MDJ_DEV=1`, `MDJ_REAL`, a 7 GB tmpfs, nothing else running): **2026-12-12 23:31:29 -
  2026-12-13 00:29:37 UTC, 474 PASS, 20 FAIL, 0 skip** (exit 20; 494 legs). **The 20 are among 6h's 21 by name** (their first 120
  characters), none new; the 21st this time TSan's Addendum 55 leg, passing by chance as in 6g's runs (the claim-word leg, §9's, failed
  again). Passing among the rest: `calldip_test`'s 80 checks on the host, under ASan+UBSan, as 32-bit and as ARMv5, the same output; 6g's
  pause legs, 6h's sims and this step's three legs through their players; `lockalloc_test` in its four builds and every sim session through
  it; the CPU legs as §9's (the back cue's two stores are in no measured path): the halving's jump 12,113 instructions at tempo 0, in phase
  12,327, the control 2,152; the library scan and the docs legs; the copy left as found. Its images are this build's: v2 `e4af1e2f…`, the
  add-on `6368d91b…`, the player test image `c5ef783a…`: reproducible. After the run the tree differs from the copy only in this addendum
  (§10) and `HANDOVER.md`'s §9 item 16; on the final tree `release/check_pins.py` PINS CONSISTENT (A60's pins), the library scan LIBSCAN
  CLEAN, `verify.sh` parses, and the docs legs' listings are whole.
- **Next** (then): a fresh agent's check of these fixes (DECISIONS Q69: a medium's fix gets one): done, §8's last item; its fixes §11.

## 11. The second check's fixes: the proofs, the build, the gate (2026-12-13)
- Both fixes edit lines in place (`src/mdj_deck.h` l.435 and l.476): every line number cited in this addendum, in Addendum 91 and in the
  review and the checks holds.
- **The rule then** (the fifth step's, §12, replaced it): a ramp on a stopped deck is stale. PLAY drops it and starts the deck as from any
  pause (l.435, before the turn-round); the preview's end ends VINYL's start as the back cue does (l.476), as CALL ends it (l.622). A brake on
  a deck still playing keeps PLAY's turn-round (a spin back up), and PAUSE during a start keeps the second step's L2 (the brake, paused the
  CDJ's way). That closed the class at PLAY and the preview's end only: until PLAY a stale ramp was still read by a hot cue, a CUE press, LOAD
  LOCK, Pro DJ Link, the sync and `mdj_deck_still` (the third check's L-3, §8; closed at the source in §12).
- **The test**: `calldip_test` 86 checks (80 before: [27] rewritten, 3 checks where it had 1; [29] 2; [30] 2), on the host, under ASan+UBSan
  with leak checks, as 32-bit and as ARMv5 under qemu, the same output (legs 890, 891 and 893 in the gate below; before it 6g's, 6h's and
  A61's blocks with the lockalloc legs on a fresh copy, `work/rel61/scratch/step4/sel61e.sh`, `sel61e.log`: every leg passing but l.857-859,
  which read §5's outputs outside that selection). Against the third step's deck (`snap_step3`) 7 of the 86 fail (`t4.sh`). The mutants
  (`work/rel61/scratch/step4/muts4.py`, `muts4.txt`): §8's four for these fixes (x48-x51) and every earlier one failing as before or more,
  but the known equal-output ones (m07, m26, m27) and, since fixB, the guard (x47), which pass.
- **Changed tests and checkers**: `tests/calldip_test.c` ([27] rewritten, [29] and [30] new, its header); `verify.sh` leg 890 (86 checks, 80
  before; its text). Nothing else in a test, checker or leg.
- **The build** (`work/rel61/scratch/step4/build61d.sh`, `build61d.log`; as §4: a fresh copy on a tmpfs, A60's delivered add-on the previous
  one; 00:57-01:02 UTC; the images deleted after): `build_images.sh` exit 3, as expected; v2 `e4af1e2f…` byte-identical to its pin; **the
  add-on `ee0eb6029eeea6abb8c18c7b79d5ae16e704605663f5713682bcd708948792fa`** (not pinned), initramfs gzip 7,287,899 B, **54,947 B of room**
  (§10: 54,805: 142 B more with more code, zopfli's way), 635 members, differing from A60's in `etc/mdj_build.txt` and `usr/bin/mdj_player`
  only (the on-box tools A60's); the player test image `6fdfff576854a084f0994d0d682f0d8d66bd5478cb8a8c757ff755cf9790be99`, 7,283,323 B,
  **59,523 B to spare**, PACKED AS THE ADD-ON (v2 NOT PACKED AS THE ADD-ON, as the leg wants); `mdj_player.armv5`
  `30a99799f08c5c978a3e7a6bfb8946ed5dc580656f05ff44668ca6960a2dc71b`, 465,556 B (48 more), built twice, identical; `mdj_probe`, `mdj_netd`,
  `mdj_input_test` and `mdj_output_test` as §4's.
- **The gate** (as §6, §9 and §10: `work/rel61/scratch/step4/vt/`, a fresh copy of the tree once the code, tests and legs were final, the
  trimmed script outside it, the build container, root, `MDJ_DEV=1`, `MDJ_REAL`, a 7 GB tmpfs, nothing else running): **2026-12-13
  01:02:34 - 01:59:54 UTC, 473 PASS, 21 FAIL, 0 skip** (exit 21; 494 legs). **The 21 are 6h's 21 by name** (their first 120 characters),
  none new, both of the container's flaky ThreadSanitizer legs failing this time. Passing among the rest: `calldip_test`'s 86 checks on the
  host, under ASan+UBSan, as 32-bit and as ARMv5, the same output; 6g's pause legs, 6h's sims and A61's three legs through their players;
  `lockalloc_test` in its four builds and every sim session through it; the CPU legs as §9's (the two fixes are in no measured path): the
  halving's jump 12,113 instructions at tempo 0, in phase 12,327, the control 2,152, the dip at +6 % 99,526 against 98,649; the library scan
  and the docs legs; the copy left as found. Its images are this build's: v2 `e4af1e2f…`, the add-on `ee0eb602…`, the player test image
  `6fdfff57…`: reproducible. After the run the tree differs from the copy only in this addendum (§11) and `HANDOVER.md`'s §9 item 16; on the
  final tree `release/check_pins.py` PINS CONSISTENT (A60's pins), the library scan LIBSCAN CLEAN, `verify.sh` parses, and the docs legs'
  listings are whole.
- **Next** (then; the third check followed, §8, and its fixes, §12): another narrow check by a fresh agent (DECISIONS Q69: a medium's fix gets
  one; `calldip_test.c` [27], [29], [30], leg 890 and the two lines of `mdj_deck.h`); then the pins (step 5: this add-on if no byte of the
  player moves), the release run on the gate VM through the lock (#19), the finish, then Sander flashes A61 by BRINGUP §5 and deletes
  `MDJ/mdj_player`; then the public repository's update (Q258).

## 12. The third check's fixes: the proofs, the build, the gate (2026-12-13)
- Every fix edits lines in place: `src/mdj_deck.h` l.424 (`mdj_plat_quit` declared ahead, beside `mdj_coast_pause`), l.472, l.476, l.622,
  l.778 and l.1233; `src/mdj_player.c` l.2303 and l.2634 (the app's USB stop in the sim's and the device's main loop). Every line number cited
  in this addendum, in Addendum 91 and in the review and the checks holds (`mdj_deck.h` 1,257 lines, `mdj_player.c` 2,662, `verify.sh` 974, as
  before).
- **The rule now** (L-3 closed where the deck stops): a stopped deck keeps no VINYL start or brake, but in SLIP PAUSE. Each stop ends its
  ramp: PAUSE's brake at its own end (l.939), the back cue (l.472), the preview's end (l.476), CALL (l.622), VINYL off (l.797), a let-go during
  PAUSE's brake (l.822), PAUSE in a coast (l.770) and, since this step, the app's USB stop (`mdj_player.c` l.2303, l.2634). The track's end,
  which the engine makes inside a render (`mdj_engine.h` l.188), and any stop that left a ramp, end it at that render's end (l.1233: a deck
  not playing, a ramp, not in SLIP PAUSE). A coast checked on a stopped deck quits as the render quits it, `mdj_plat_quit(d,0)`, and starts
  nothing (l.778). SLIP PAUSE keeps its brake on the stopped deck (a hot cue let go in it, l.490; a loop left in it, l.728; the USB stop or
  the track's end in it): PLAY there spins up from the speed the brake had (l.431-433), as before. That exception leaves the class open inside
  SLIP PAUSE (the final check's L-1, §8; A60 the same; recorded, not fixed in A61): such a brake, running out on the stopped deck at a quarter
  of its rate, still slows a hot cue and keeps LOAD LOCK and the sync's logic busy until it ends, and a VINYL start the exception keeps there
  (nothing in SLIP PAUSE reads one) keeps LOAD LOCK busy and counts as moving for Pro DJ Link; [33] pins the exception from one side only (its
  L-2). fixB (l.435) stays at PLAY as the net for a stop between two renders (the main loop's key handlers and stores run between the audio
  thread's renders, under the deck lock). A back cue, CALL or the preview's end during a coast ends the coast with the deck, as the render's
  l.1071 does (L-4), so a PLAY before the next render plays. A stop that is no key handler (the track's end inside a render, the USB stop,
  SLIP PAUSE's pad release l.490, a loop left in it l.728) still leaves a coast on until the next render or the reader's next read, about a
  millisecond, and a PLAY in that window is taken as PAUSE (the final check's L-3, recorded). Real time: integer compares and stores in the
  render and the key handlers, and `mdj_plat_quit`'s stretcher restart on a coast (those three paths' seek restarts it already); no
  allocation, lock, print or system call.
- **The check's probes on this tree** (`work/rel61/scratch/step5/probes.txt`: `check3/probe/p.c` and `endplay.c` built against the
  fourth step's deck and this one): P1 and P2 play as before (5,120 of 5,120 frames in 20 periods after PLAY); P3 bit for bit from
  the called point, as before; P4: no ramp outlives the render that stopped the deck (from the probe's point the 2 s start lasted the 129
  periods to the track's end, playing, and the 1 s brake 4; before, 819 and 503, run on on the stopped deck); P5: the hot cue plays on at full
  speed, 51,200 of 51,200 frames, the deck at 300,000 + 51,200, as the control (38,720 before, braking to a stop); P6: the preview at full
  speed, 51,200 frames, PLAY after its release 5,120 in 20 periods, as the control (38,720 and 0 before); P7: 5,120 frames (0 before);
  `endplay.c`: PLAY at the track's end with a 1 s start, one render: no ramp, LOAD LOCK free (a start for 4.00 s before).
- **The tests**: `calldip_test` 100 checks (86 before). [26] (M1) reads the ramp right after the back cue, before any render (the render's
  rule ends it too: M1 reverted passed otherwise). [27] rewritten, 7 checks (3 before): the track's end during a 2 s start (the start ended in
  that render, the flag cleared: PLAY starts the deck, VINYL's start from 0, no pause), during a 1 s brake (P1: the brake ended; PLAY at the
  end starts the deck; after a search back to 10 s PLAY plays there, sound from its first period), the end during a start and a search back
  100 ms after it (PLAY starts there), PLAY at the track's end with a 1 s start (no ramp after that render, the deck still: LOAD LOCK free;
  `endplay.c`), the net (a bare stop, `clk.playing=0`, during a start and during a brake, PLAY before the next render: the ramp dropped, the
  deck started: y60 fails it), and the app's USB stop during a 1 s brake as the bare store it was, renders, PLAY (P2). [30] rewritten, 5
  checks (2 before): a back cue or CALL during a coast ends the coast with the deck; the coast's end read before the next render starts
  nothing; PLAY plays, the CALL case bit for bit from the called point with no VINYL start (L-2); a coast checked on a stopped deck quits, and
  with SLIP's scratch coasting it quits as the render does, with no return to the shadow; the net on a called point (a start left there, PLAY
  before a render: bit for bit from it, no VINYL start: y67 fails it). [31] new, 2 checks (P5, P6): a bare stop during PAUSE's 1 s brake: the
  next render ends the brake; a hot cue then plays on at full speed (51,200 frames in 200 periods, the deck at the hot cue + 51,200); CUE then
  previews at full speed, its release returns to the cue, and PLAY plays. [32] new, 3 checks (P7): a back cue, CALL or the preview's end
  during a coast, PLAY at once: the deck plays (from the called point bit for bit). [33] new, 2 checks: SLIP PAUSE keeps its brake on the
  stopped deck (a hot cue pressed and let go in it; a bare stop in it): after two renders PLAY spins up from the speed the brake had, not from
  0 (SLIP PAUSE's exception taken out fails it). On the host, under ASan+UBSan with leak checks, as 32-bit and as ARMv5 under qemu, the same
  output (legs 890, 891 and 893 in the gate below). Against the fourth step's deck (`snap_step4`, `work/rel61/scratch/step5/t5.sh`) 13 of the
  100 fail, each the case it names. The app's USB stop's own end of the ramp is in no test: the deck's test cannot run the main loop, the
  hot-plug sim (Addendum 35) runs no VINYL brake, and the render ends such a ramp within a period anyway ([27]'s and [31]'s bare-store cases):
  with the store as it was, the deck behaves the same after its next render.
- **The mutants** (`work/rel61/scratch/step5/muts5.py`, `muts5.txt`, 67 on the 100 checks): y60 fails 1 ([27]'s net on a brake), y67 1 ([30]'s
  net on a called point); the render's rule taken out 6, kept only for a stop in that render 3, only with the end's flag 3, without SLIP
  PAUSE's exception 2 ([33]), for a brake only 2, for a start only 4; the coast check's quit taken out 2, the quit with the check run on after
  it 1 ([30]'s SLIP case: it returned to the shadow); a coast kept at the back cue 2, at the preview's end 1, at CALL 2, at all three 5; this
  step's deck fixes all taken out (the fourth step's deck) 13. fixB's (x48-x51) fail 3, 3, 2 and 5 (5, 5, 2 and 7 at the fourth step: the
  render's rule now ends [27]'s and [30]'s earlier ramps first, and the net's cases reach fixB); M1 reverted (x46) 2, again since [26] reads
  before a render; every other earlier one fails as before; the known equal-output ones (m07, m26, m27) and the guard (x47) pass, as at the
  fourth step.
- **Changed tests and checkers**: `tests/calldip_test.c` ([26] reading the ramp before a render; [27] and [30] rewritten; [31]-[33] new; its
  header); `verify.sh` leg 890 (100 checks, 86 before; its text). Nothing else in a test, checker or leg.
- **Before the gate** (`work/rel61/scratch/step5/sel61f.sh`, `sel61g.sh`, their logs; fresh copies of the tree in the build container, no
  `MDJ_REAL`): the fourth step's selection (6g's, 6h's and A61's blocks with the lockalloc legs) and the deck's legs elsewhere: §5's
  `deck_test`, `scratch_test`, `transport_test` (SLIP from a paused deck, SLIP PAUSE in VINYL only, the paused jog, SEARCH's tap), `cues_test`
  and its sims (the scripted session, SLIP PAUSE, test players 4's and 5's deck fixes, the second session, the jog display); §7's 32-bit deck,
  transport, scratch and cues tests and those sims; 6a-6d's `reader_test`, `farjump_test`, `rdmain_test`, `nudge_test` and the nudge through
  the players, `backspin_test`, `knob_test`, the VINYL rule, the knobs, VINYL off in a coast, the far backspin and the silent stop through the
  host and ARMv5 players, `fillorder_test`, `refresh_retry_test`, `preroll_test`: 96 distinct legs (114 runs in the two passes), every one
  passing (the first pass's seven failures were legs that read §5's track variable or its outputs outside their section; in the second pass,
  with them, they pass).
- **The build** (`work/rel61/scratch/step5/build61e.sh`, `build61e.log`; as §4: a fresh copy on a tmpfs, A60's delivered add-on the previous
  one; 02:56-03:01 UTC; the images deleted after): `build_images.sh` exit 3, as expected; v2 `e4af1e2f…` byte-identical to its pin; **the
  add-on `f66d3ff705312554585aea3a06324ce88a2d55a848306ac888301a4d1b8b8c5c`** (not pinned), initramfs gzip 7,287,995 B, **54,851 B of room**
  (§11: 54,947: 96 B less), 635 members, differing from A60's in `etc/mdj_build.txt` and `usr/bin/mdj_player` only (the on-box tools A60's and
  §11's, byte for byte); the player test image `cf80f231dec641694948d38153ee1e5559429bea8ae9d14b0fe1b44af771e1de`, 7,283,295 B, **59,551 B to
  spare**, PACKED AS THE ADD-ON (v2 NOT PACKED AS THE ADD-ON, as the leg wants); `mdj_player.armv5`
  `1174c9a80567020d8d2da580d7547a83d6830b19999e506d55f8545a9c593e6b`, 465,548 B (8 fewer), built twice, identical.
- **The gate** (as §6 and §9-§11: `work/rel61/scratch/step5/vt/`, a fresh copy of the tree once the code, tests and legs were final, the
  trimmed script outside it, the build container, root, `MDJ_DEV=1`, `MDJ_REAL`, a 7 GB tmpfs, nothing else running): **2026-12-13 03:04:08 -
  04:01:02 UTC, 473 PASS, 21 FAIL, 0 skip** (exit 21; 494 legs). **The 21 are 6h's 21 by name** (their first 120 characters;
  `work/rel61/scratch/step5/vt/cmpfail.sh`), none new, both of the container's flaky ThreadSanitizer legs failing this time. Passing among the
  rest: `calldip_test`'s 100 checks on the host, under ASan+UBSan, as 32-bit and as ARMv5, the same output; the deck's legs elsewhere (§5's
  deck, transport, SLIP PAUSE and scripted sessions, §7's 32-bit ones, 6b's nudge and 6c's VINYL rule, knobs and coast legs through their
  players, 6d's far backspin and silent stop); 6g's pause legs, 6h's sims and A61's three legs through their players; `lockalloc_test` in its
  four builds and every sim session through it; the CPU legs, measured again since the render's rule is in their path: the dip at +6 % 99,515
  instructions a period on average against its hard join's 98,640, the halving's jump 12,016 at tempo 0, in phase 12,231 against the control's
  2,140, within the legs' bounds and each a little below §9's, which §11 kept (99,526, 98,649, 12,113, 12,327, 2,152); the library scan and
  the docs legs; the copy left as found. Its images are this build's: v2 `e4af1e2f…`, the add-on `f66d3ff7…`, the player test image
  `cf80f231…`: reproducible. After the run the tree differs from the copy only in this addendum (§12) and `HANDOVER.md`'s §9 item 16; on the
  final tree `release/check_pins.py` PINS CONSISTENT (A60's pins), the library scan LIBSCAN CLEAN, `verify.sh` parses, and the docs legs'
  listings are whole.
- **Next** (then; the final check followed, §8, its three lows recorded, not fixed; the pins, §13): a fresh check of the changed tests
  (DECISIONS Q69: `calldip_test.c` [26], [27] and [30]-[33] and leg 890, with this step's lines of `mdj_deck.h` and `mdj_player.c`); if it
  finds only lows, they are recorded and the release run follows: the pins (step 5: this add-on if no byte of the player moves), the release
  run on the gate VM through the lock (#19), the finish, then Sander flashes A61 by BRINGUP §5 and deletes `MDJ/mdj_player`; then the public
  repository's update (Q258).

## 13. The pins (2026-12-13)
`release/build_images.sh` on this tree (stock `d0983e3f…`, A60's add-on as the previous image; on a tmpfs in the build container, the images
deleted after; `work/rel61/scratch/step6/build61g.sh`, `build61g.log`): exit 0, both images byte-identical to their pins; the player
deterministic; v2 `e4af1e2f…` byte-identical to its pin, unchanged; the add-on
`f66d3ff705312554585aea3a06324ce88a2d55a848306ac888301a4d1b8b8c5c`, 11,672,096 B, its initramfs gzip 7,287,995 B (54,851 B of room); 635
members as in A60's image, two differing: `etc/mdj_build.txt` and `usr/bin/mdj_player` (the ARMv5 player `1174c9a8…`). Pinned in verify.sh
(V3_SHA and leg 128's text), docs/RELEASES.md (A61's row CLEARED, A60's WITHDRAWN), BRINGUP §5, HANDOVER §2 (its table and room, and the lines
naming A60's add-on, marked withdrawn), SAFETY §4, the README and AGENTS.md's room; `release/check_pins.py`: PINS CONSISTENT; the library scan
LIBSCAN CLEAN; `verify.sh` parses. No code, test or leg changed since §12 (`work/rel61/snap_step5`, the checked tree). The release run is #19.
## 14. The release run and the finish (2026-12-13)
The candidate applied to the main tree and pinned (§13), committed as 7a9f611 and not pushed until the finish (the main tree's
own DECISIONS.md kept: Q260 came after the candidate's copy). The lock installed on the gate VM from that tree first
(`tools/gatevm/install.sh`: its tests 254 and 76 cases right). Release run #19 on the gate VM, as root through `vm-exclusive
gate`, on a `git archive` of that commit (581 files, equal to the commit's by a hash of every file): its inputs checked (the four
arguments and MDJ_REAL's 52 files), 2026-12-13 04:33:29-05:56:36 UTC (83 minutes), 498 PASS, 0 FAIL, 0 skip, verify exit 0.
`release/build_images.sh` on the VM from the same tree: exit 0, both images byte-identical to their pins (the add-on's initramfs
gzip 7,287,995 B, 54,851 B of room). `release/finish_release.sh 19` passed: the clearing log `logs/verify_addon.txt` (498 PASS;
the tree's manifest before and after the run equal, `0ec270ac…`), the project zip (581 files, under one top folder `mdj/`),
and the delivery `delivery_a61/` with SHA256SUMS (`mdj_addon.gci` `f66d3ff7…`, `mdj_instrument_v2.gci` `e4af1e2f…`,
`mdj_project.zip` `0197f593…`). Release A61 is cleared.

# Addendum 93 — the public repository updated to release A61 (2026-12-17; documents and the private exporter only)

## 1. What was published
The public repository (Addendum 88) got its second commit, `07e6be3` ("Deckromancer: release A61", on `09d9c6b`), pushed on
2026-12-17 at 22:29 UTC by Sander's go (DECISIONS Q263; the update itself Q261). It holds exactly the copy
`maint/github/export_public.py` made from this tree at d548a74 (release A61's tree, Addendum 92, and documents since): 517 files,
manifest `7edb3af1…`. Against the first publication: 12 files added, 27 changed, none removed (the player's A61 code, its new tests
and simulation scripts, `firmware/packing_check.py`, Addenda 88-92, RELEASES, BRINGUP, SAFETY, the README and A61's clearing log).
The author and committer are his GitHub no-reply address (Q238); no private history (Q101).

## 2. The exporter (main 2c81a96)
Three changes, each found by the export itself stopping:
- the text cap from 1.5 MiB to 2 MiB: this record had grown to 1.69 MB (Sander's Q262, instead of archiving closed addenda again
  as on 2026-11-15, Q66); 2 MiB still stops a dump of anything firmware-sized;
- redaction 10 counts 28 places (21 before): seven new places of the build container's host name standing alone, in Addenda 88-92;
- a new redaction: the public repository's address in Addendum 88 §1, which names the owner's account (the privacy scan refuses the
  account's name), becomes "This public repository".
Its selftest passed.

## 3. The checks of the copy
- The export's own checks (the documentation checks, the privacy scan, the library check) passed, with the same copy from the tree
  before and after the exporter's commit.
- In the copy: `release/check_pins.py` PINS CONSISTENT; `player/tests/libscan.py` (the export, then the tree) LIBSCAN CLEAN, its 16
  line allowances withdrawn as the export redacts those lines (and CLEAN on the tree); gitleaks (Q228's v8.30.1) over the copy and
  over the clone's two commits: no leaks; the unit's network key in neither tree.
- An independent check of the copy by a fresh agent (`work/pubsync61/CHECK_COPY.md`, 19:51-20:16 UTC; its own reader of the private
  export, comparisons in memory only; every changed file's diff and every added file whole): 0 high, 0 medium, 2 low.
  - L1: Addendum 88 §2's list of the last check's findings said more about the library than the record should. Fixed: the list
    replaced by a pointer to that check's private notes (d548a74).
  - L2: short quotes of Sander's words (his reports from the unit, two option texts) kept, the record's practice (LASTCHECK L6).

## 4. The gate on the public copy
A development run of `verify.sh` on the gate VM, as root through the lock, on the copy before L1's fix (manifest `7f24448a…`):
2026-12-17 19:50:10-21:14:26 UTC, 498 PASS, 0 FAIL, 0 skip (exit 99), the count of A61's release run. The published copy differs from
it only in Addendum 88 §2's paragraph, which the exporter's checks, `check_pins.py`, `libscan.py` and gitleaks passed (as for the
first publication, Addendum 88 §3).

## 5. Not verified; next
GitHub's rendering of the changed documents. Issue #1 on the public repository (2026-12-13, a user's suggestion to boot a new
system from the USB stick through U-Boot) was read with Sander; his reply, drafted with him (Q264), was posted by him at
22:50 UTC.
The next publication follows the next release, as PUBLISH.md "Later publications" lists.

# Addendum 94 — release A62 candidate, the tidy-up round: A61's three recorded lows, the record archived, the public wording (2026-12-18; reviewed: nothing above low; cleared by release run #20)

Sander's decision behind it: DECISIONS Q265 (2026-12-17 23:08 UTC, "What should come next?": **Tidy-up round**, "For the next release:
A61's three small recorded issues (all in A60 too), the 1.7 MB research record archived as in November, and the public README's 'our' made
neutral"). This is that round's first step: the three lows A61's final check recorded and did not fix (Addendum 92 §8, its last item;
`work/rel61/patches/CHECK4_A61.md`, its probes `work/rel61/check4/probe/p.c`, `q.c`, `k.c`, `c.c`), two fixed and one test strengthened,
each with a test that fails without it. Made in `work/rel62/fix/mdj`, a copy of the main tree at 0407d49 (`work/rel62/base`, untouched); the
whole change: `work/rel62/patches/A62_step1.patch` (`diff -ruN base fix/mdj`, outside the tree). Changed: `player/src/mdj_deck.h` (four
lines in place, l.426, l.461, l.485 and l.1233: every line number of Addendum 92 holds; 1,257 lines), `player/tests/calldip_test.c`,
`verify.sh` leg 890 (its counts and text; 974 lines), two rows of `player/README.md`, this addendum. Unchanged: the boot path, the
builders, the packer, the on-box tools, `atomics.c` and `atomics_mt.c`, `firmware/`, `player/src/mdj_player.c`, every other test, checker
and leg, `docs/RELEASES.md` and every pin. Scratch outside the tree: `work/rel62/scratch/` (the probes, the mutants, the selections, the
build, the gate).

## 1. L-1: a VINYL start kept on the stopped deck in SLIP PAUSE (fixed)
- **The finding** (A60 too): A61's render ends a ramp on any stopped deck but in SLIP PAUSE (l.1233), whose PLAY reads the brake
  (l.431-433). The exception also kept a VINYL start, which nothing in SLIP PAUSE reads (PLAY there starts from 0 unless it brakes,
  l.433): a let-go under a hot cue held in SLIP PAUSE starts VINYL's start, letting the pad go stops the deck (l.490), and the start ran on
  the stopped deck at a quarter of its rate (64 frames a period: l.1146, l.1161) for 0.87 s after a 1 s start (k.c), LOAD LOCK refusing a
  load ("PAUSE FIRST", `mdj_player.c` l.818) and Pro DJ Link counting the deck as moving (l.1077) meanwhile.
- **The change** (l.1233, in place, the form the check proposed): the exception is SLIP PAUSE's brake alone,
  `!(d->slip_paused&&d->ramp_dir<0)`. A start on a stopped deck in SLIP PAUSE now ends at the end of the render, as on any stopped deck;
  a hot cue pressed after it plays at full speed, as after any stop (Addendum 92 §12, [31]; `work/rel62/scratch/probe/k2.c`, k.c's case
  then a hot cue: + 10,240 frames in 40 periods, + 9,188 before, the stale start's rest), the one change to be heard; PLAY from SLIP PAUSE
  starts VINYL's start from 0, as before. k.c on this tree: the start ended in the render after the pad's release, LOAD LOCK free at once
  (0.87 s before). Real time: one integer compare more in the render. The app's USB stop (`mdj_player.c` l.2303, l.2634) is not changed: in
  SLIP PAUSE it leaves the ramp to the deck, so a start there lasts until that render's end, one period at most, as a ramp any stop between
  two renders leaves (its store is in no deck test: Addendum 92 §12).
- **Kept as it is: SLIP PAUSE's brake** (what the CDJ does here is not measured, and W59 asks to copy the CDJ). A brake kept on the stopped deck in SLIP PAUSE (a
  hot cue let go in it, l.490; a loop left in it, l.728; the track's end or the USB stop in it) still reaches a hot cue pressed meanwhile,
  which plays braking (p.c case 3, on this tree as on A61's: the end during SLIP PAUSE's 1 s brake, a hot cue held 100 periods: 25,600
  frames of sound covering 8,937 of the track's frames), and keeps LOAD LOCK and the sync's logic (l.1210, l.1257) busy until it runs out at
  a quarter of its rate (q.c: 0.89 s for the brake alone, 3.49 s with a hot cue pressed and let go 20 periods into it).
  **Open question for a CDJ measurement** (the CDJ-2000NXS2 or its emulator; VINYL mode, SLIP on, a STOP time of about 1 s): PAUSE (SLIP
  PAUSE's brake), then a hot cue pressed during the brake: does the CDJ play the hot cue at full speed, or braking with the brake? Let go of
  it: does the brake go on, and does PLAY then spin up from the speed the brake had (as ours does, [33])? Until it is measured ours stays.
- **Test**: `calldip_test` [33]'s third check (k.c's case): VINYL with SLIP, a 1 s start and brake; SLIP PAUSE, its brake run out; a hot
  cue held, a hand resting on the platter 40 periods (the touch's brake) and off it (the let-go's VINYL start); the pad let go (SLIP
  PAUSE's silence, the start on the stopped deck): after the next render no ramp, the deck still in SLIP PAUSE, LOAD LOCK's "playing"
  (`clk.playing || ramp_dir`) and Pro DJ Link's "moving" (`(clk.playing || ramp_dir > 0) && !ended`) both 0; PLAY then ends SLIP PAUSE
  with VINYL's start from 0. **Fails without it**: A61's exception back (z00) fails it, 1 of the 110.

## 2. L-2: [33] pinned the exception from one side only (the tests' strength)
- **The finding**: the exception widened to a slipping deck (`!d->slipping`) passed all 100 checks, though the difference shows (p.c
  case 6: SLIP and VINYL, a 2 s start, a slip hot cue held into the track's end: A61's rule ends the start, LOAD LOCK free; widened, it
  stayed until the pad was let go).
- **Tests**: [33]'s fourth and fifth checks. SLIP and VINYL, a 2 s start and brake, a slip hot cue 0.1 s before the end pressed during the
  start and held (slipping, not SLIP PAUSE): (4) the track's end reached during the start (p.c case 6); (5) PAUSE under the pad late in
  the start, which l.435 turns into the brake (not SLIP PAUSE: l.435 returns before SLIP PAUSE is set), the end reached in the brake. Each
  time the ramp was on going into the render that reached the end and is ended in it, the pad still held: LOAD LOCK free. With [33]'s
  first two (SLIP PAUSE's brake kept) and its third (a start in SLIP PAUSE ended) the exception is pinned from every side: kept for SLIP
  PAUSE's brake and nothing else. **Fail**: widened to a slipping deck (z01) 3; to a brake on a slipping deck (z02) 1, the fifth; to a
  brake with SLIP on (z03) 1; SLIP PAUSE's start kept instead of its brake (z04) 3; no exception (z05) 2, [33]'s first two. The fourth and
  fifth pass on A61's deck: they pin its rule against a widening.

## 3. L-3: PLAY taken as PAUSE in the millisecond after a stop that is no key handler (fixed)
- **The finding** (A60 too; theoretical): a stop that is no key handler (the track's end inside a render, `mdj_engine.h` l.188; the app's
  USB stop; SLIP PAUSE's pad release, l.490; a loop left in SLIP PAUSE, l.728) leaves a coast on until the next render (l.1071) or the
  reader's next read (l.778) quits it, about a millisecond; a PLAY in that window went to l.426, PAUSE during a coast (test player 6c), and
  the deck stayed stopped (c.c case A: SLIP PAUSE, the pad let go during a coast, PLAY at once: still in SLIP PAUSE, 0 frames in 20
  periods). **Found with it here**, the same window (`work/rel62/scratch/probe/s.c`, `e.c`): a hot cue or CUE pressed there set the deck
  playing with the coast still on, so the cue followed the stale coast, and the coast's end then started VINYL's start from its speed: a
  hot cue after SLIP PAUSE's pad release during a backspin's coast had the deck at the hot cue + 6,316 frames after 40 periods (+ 10,240
  after a render), CUE after the USB stop + 7,693 (+ 10,240). A forward coast, the only one the track's end can leave, changed nothing a
  cue plays (s.c's forward rows: its end plays at once); at the end only PLAY was wrong (taken as PAUSE: the CDJ's pause state set there).
- **The change** (in place: l.426, l.461, l.485): a coast on a stopped deck is stale (a coast begins only at a let-go on a playing deck,
  l.821, and the render and the reader quit one on a stopped deck), and the three keys that start a stopped deck quit it first,
  `mdj_plat_quit(d,0)`, as the next render would (l.1071): PLAY (l.426: during a coast on a playing deck PAUSE still, 6c's; on a stopped
  deck the quit, then PLAY as from any stop: in SLIP PAUSE the pause ends), CUE's paused branch (l.461) and a hot cue (l.485, on a stopped
  deck only). It is small and safe: each does to that coast what the next render or read does a moment later, and on a playing deck
  nothing changes ([34]'s last check: a hot cue keeps the coast, PLAY pauses at once). No audio-thread code: the three are key handlers,
  run under the deck lock by the 1 ms reader (at once, for a key that touches the deck only: `mdj_player.c` l.1944) or by the main loop, as
  the back cue's, CALL's and the preview's end's quit (Addendum 92 §8, the third check's L-4); `mdj_plat_quit` clears the flag and restarts
  the stretcher (`mdj_stretch_restart`: `mdj_kl_reset`'s stores and a memset of its overlap), no allocation, lock, print, wait or system
  call (the reader's rules, leg 633, as the audio thread's).
  At the keys, not at each stop: the stops are the render (the audio thread), the app's USB store (twice in `mdj_player.c`, which no deck
  test runs) and two key handlers, and any stop added later would need it again; the keys are where a stale coast acts. Its other readers
  end with the next render or read: the sync's and the beat's logic (`mdj_player.c` l.974, l.1040) return on a stopped deck, the display's
  pass reads `mdj_deck_still` (a millisecond late at worst), and a touch takes a stale coast over as a catch (the scratch's path; the
  stretcher restarted at its let-go). Like fixB for a ramp (Addendum 92 §8: the net at PLAY) this is a net at the keys; l.1071 and l.778
  stay.
- **Tests**: `calldip_test` [34] new, 7 checks. VINYL, a 1 s start and brake: (1)-(3) a backspin's coast under way (half speed, as [30]
  and [32] set one) when SLIP PAUSE's pad is let go (l.490), when a hot loop played in SLIP PAUSE is left (EXIT, l.728), and at the app's
  USB stop (its store), then PLAY before the next render: the deck plays, sound from the first period (20 periods, 5,120 frames), SLIP PAUSE
  ended in the first two (c.c case A's 0 frames before); (4) the track's end reached in a render during a forward coast, PLAY before the
  next render: the deck set playing, no pause set; (5) a hot cue after SLIP PAUSE's pad release during a backspin's coast and (6) CUE after
  the USB stop during one, each before the next render: at full speed from its point, 10,240 frames in 40 periods, the deck at the point
  + 10,240, no ramp; (7) on a playing deck a coast is left alone: a hot cue keeps it, PLAY pauses at once (6c). **Fail without it**: all
  three quits taken out (z12) 6, (1)-(6); PLAY's (z06) 4, (1)-(4); PLAY skipping the PAUSE but keeping the coast (z07) 4; CUE's (z09) 1;
  the hot cue's (z10) 1; PLAY's quit for a playing deck's coast too, 6c's PAUSE in a coast gone (z08) 1, (7), and 1 of `backspin_test`'s
  35, its [7]; the hot cue's guard taken out (z11) 1, (7).
- **[32] strengthened** (A61's L-4 test): it now reads the coast ended at the stop itself (the back cue, CALL, the preview's end), before
  PLAY. PLAY's new quit would hide a stop that kept its coast: with [32] as it was, A61's L-4 mutants failed less (the back cue's 1, the
  preview's end's 0, CALL's 1, all three 2; A61's fifth step 2, 1, 2, 5); now as there.

## 4. The tests and the gate's legs
- `calldip_test` 110 checks (100 before): [33] 5 (2 before: §1's and §2's three), [34] new 7, [32] reading the coast before PLAY; its
  header. On the host, under ASan+UBSan with leak checks, as 32-bit and as ARMv5 under qemu-arm, the same output (legs 890, 891 and 893 as
  `verify.sh` runs them, `work/rel62/scratch/sel/legs890.sh`, `legs890.log`: every output `8eb678883c122c10…`, 110 ok lines, no sanitizer
  line). Against A61's deck (the base tree's `src`, `work/rel62/scratch/t1.sh`) 7 of the 110 fail: §1's check and [34]'s first six; §2's
  two and [34]'s seventh pass there (they pin what stays).
- `verify.sh` leg 890: its counts 100 to 110 (`PASSED: 0 failure(s) (110 checks)` and 110 ok lines) and its text ([32]'s read, [33]'s
  three, [34]; the text named 86 checks since A61's fourth step, its counts 100 since the fifth: it now names 110). Legs 891 and 893
  unchanged (they compare with the host's output). Nothing else in a test, checker or leg.
- The probes (`work/rel62/scratch/probe/probes.txt`: p.c, q.c, k.c, c.c, s.c, e.c on the base tree's deck and on this one): k.c's start
  ended at the release's render (0.87 s before); c.c case A: PLAY plays, 5,120 frames in 20 periods (0 before); s.c: a hot cue before the
  next render as after it in all eight cases; p.c case 3 and q.c unchanged (SLIP PAUSE's brake, §1); p.c's other cases and case 6 as before.

## 5. The mutants
`work/rel62/scratch/mut/muts62.py`, `muts62.txt`: each on a copy of `player/src` and the tests, `calldip_test` built with leg 890's host
flags and `backspin_test` with leg 691's (`-Wall -Wextra -Werror`), both run; 81 mutants: this step's 14 (z00-z13) and A61's fifth step's
67 (`work/rel61/scratch/step5/muts5.py`, read from it; the render's line brought to this tree). This step's: z00 1, z01 3, z02 1, z03 1,
z04 3, z05 2 (§1, §2); z06 4, z07 4, z08 1 (and `backspin_test`'s [7]), z09 1, z10 1, z11 1, z12 6 (§3); this step's deck changes all reverted
(A61's deck, z13) 7. A61's 67: 61 fail as at its fifth step and 6 more often ([33] and [34] see them too: the render's rule reverted 9,
6 there; kept only for a stop in that render 4, 3; only at the end's flag 4, 3; a brake ended and a start kept 4, 2; a start ended and a
brake kept 5, 4; the fifth step's deck fixes all reverted 16, 13), none less (L-4's as there, 2, 1, 2 and 5, since [32]'s change, §3); the
known equal-output ones (m07, m26, m27) and A61's redundant guard (x47) pass, as there. `backspin_test` fails for z08 alone (its [7]; two
dip mutants, m22 and m26, do not build under its `-Werror`, an unused variable).

## 6. Before the gate
`work/rel62/scratch/sel/sel62a.sh`, `sel62b.sh` (A61's fifth step's `sel61f.sh` and `sel61g.sh` with this tree; fresh copies in the build
container, no `MDJ_REAL`): the lockalloc legs, test players 6g's and 6h's and A61's blocks and the deck's legs elsewhere (§5's deck,
scratch, transport and cues tests and their sims, §7's 32-bit ones, 6a-6f's reader, farjump, rdmain, nudge, backspin and knob tests, the
VINYL rule, the knobs, VINYL off in a coast, the far backspin, the silent stop, refresh and preroll through the players), 2026-12-17
23:33-23:50 UTC: 96 distinct legs (114 runs in the two passes), every one passing; the first pass's seven failures are the legs that read
§5's track variable or its outputs outside their section, as in A61's fifth step, and pass in the second pass with them. The copies left
as found.

## 7. The build (HANDOVER §7 step 4; not pinned, never flashed)
`work/rel62/scratch/build/build62.sh`, `build62.log` (A61's fifth step's `build61e.sh` with this tree: `release/build_images.sh` on a
fresh copy on a tmpfs in the build container, A61's delivered add-on the previous one, then the player test image as `verify.sh` §3 builds
it and `firmware/packing_check.py` on it and on v2; 2026-12-17 23:55 - 2026-12-18 00:00 UTC; the images deleted after): `build_images.sh`
exit 3, as expected for a new player; v2 `e4af1e2f…` byte-identical to its pin; **the add-on
`5dd35a731c4ac9bc8b4d692cc2b6860ee568ee8d2c9a095efa80f87e9de0700d`** (not pinned), initramfs gzip 7,287,681 B, **55,165 B of room** (A61's
54,851: 314 B more with more code, zopfli's way), 635 members as in A61's image, differing in `etc/mdj_build.txt` and `usr/bin/mdj_player`
only (`mdj_netd`, `mdj_input_test`, `mdj_output_test` and `mdj_probe` A61's, byte for byte); the player test image (NEVER FLASH)
`73b6077a07c1e9b334dd85d246549270fcdd232c9254fa965f9bc00c2bea8d27`, 7,283,291 B, **59,555 B to spare** (A61's 59,551), PACKED AS THE ADD-ON
(v2 NOT PACKED AS THE ADD-ON, as the leg wants); `mdj_player.armv5` `8b5549826cfe4563450e58c67a7f0a6fc1882f61f2486e2f3e346850de0e085d`,
465,668 B (120 more than A61's), built twice, identical. The binding limit stays the add-on's room. The copy left as found.

## 8. The gate
As A61's steps (Addendum 92 §9-§12): `work/rel62/scratch/vt/` (`mk_trim.sh`, `run_trim.sh`), a fresh copy of the tree once the code, tests
and legs were final, the trimmed script outside it (`verify.sh` less §4, the logger's test, which needs mknod), the build container, root,
`MDJ_DEV=1`, `MDJ_REAL`, a 7 GB tmpfs, nothing else running: **2026-12-18 00:01:26 - 00:58:03 UTC, 473 PASS, 21 FAIL, 0 skip** (exit 21;
494 legs). **The 21 are A61's fifth step's 21 by name** (their first 120 characters, `cmpfail.sh`; leg 128's title names the pinned add-on,
A60's there and A61's here, read as one), themselves test player 6h's: none new, none missing, both of the container's flaky ThreadSanitizer
legs failing this time. Passing among the rest: `calldip_test`'s 110 checks on the host, under ASan+UBSan, as 32-bit and as ARMv5, the same
output (legs 890, 891, 893); the deck's legs elsewhere (§5's deck, transport, SLIP PAUSE and scripted sessions, §7's 32-bit ones, 6b's nudge,
6c's VINYL rule, knobs and coast legs, 6d's far backspin and silent stop, through their players); 6g's pause legs, 6h's sims and A61's
legs through their players; `lockalloc_test` in its four builds and every sim session through it; the CPU legs, the render in their path,
each count A61's to the instruction (the dip at +6 % 99,515 a period against its hard join's 98,640, with MASTER TEMPO 226,577 against
226,054; the halving's jump 12,016 at tempo 0, in phase 12,231, the control 2,140; 6g's pause at +6 % 17,055,502 instructions a second against
playing's 16,918,207, with MASTER TEMPO 38,982,677 against 38,946,846: on a playing deck the render's new compare is never reached); the
library scan and the docs legs; the copy left as found. Its images are §7's: v2 `e4af1e2f…`, the add-on `5dd35a73…`, the player test image
`73b6077a…`: reproducible. After the run the tree differs from the copy only in this addendum (§1's hot cue and a line's wrap, §3's wording, this section);
on the final tree `release/check_pins.py` PINS CONSISTENT (A61's pins), the library scan LIBSCAN CLEAN, `verify.sh` parses.

## 9. The round's other parts: the record archived, the public wording neutral (main 63b06c7; documents and the private exporter)
- **The record archived** (Q265, "as in November"): Addenda 58–89 moved unchanged from `docs/FINDINGS.md` to the new
  `docs/FINDINGS-archive-2.md` (about 1.5 MB with its header). The live record keeps the original findings and Addenda 90 on (193 KB at the move, 214 KB with this addendum), as
  Addenda 1–57 went to `docs/FINDINGS-archive.md` on 2026-11-15 (Q66; that file is untouched below its line, and its header names the
  second archive). A reference to "FINDINGS Addendum N" with N from 58 to 89 means the new file; `AGENTS.md`, `README.md`, `HANDOVER.md`
  and `release/REVIEW_PROMPT.md` name it. Nothing in the gate reads the record by name (`release/check_pins.py` reads RELEASES, README,
  SAFETY, BRINGUP, HANDOVER and AGENTS; `verify.sh` none of the record).
- **The private exporter followed the text** (`maint/github/export_public.py`): its 13 redaction rules whose places all moved now name the
  new file; the build container's standalone name splits into 4 places (the live record) and 24 (the archive); the selftest plants into
  its rule's own file; the ten reviewed lines (2 single-line exceptions, 8 rewrites) whose keys covered the old file's name got keys over
  the new one, by the export's own keyed pin. The proof: the tree exported before the move (0407d49, with its own exporter) and after it
  (63b06c7) gives copies equal but for the move. The moved and the kept addenda are byte-identical in both; only the new file, the two
  archive notes and the README's file table differ. The export of 63b06c7 passes every check (EXPORT OK, 518 files), and so does its
  selftest.
- **The public wording neutral** (Q265; W61: he is the project's sole developer): "our" in the public README's front part
  (`maint/github/overlay/README.md`, four places, and two "ours" the review found: §10 L-1), the developer guide
  (`maint/github/overlay/docs/DEVELOPING.md`, five on four lines) and the tree's README (two) became "the player", "the add-on's", "the
  project's" or "this project".

## 10. The independent review (2026-12-18 01:04-01:35 UTC; `release/REVIEW_PROMPT.md`)
A fresh agent that had not seen the work reviewed the candidate (`work/rel62/cand`: the main tree at 63b06c7 with this step's patch and
this addendum) against release A61's tree (`work/rel62/prev61`, 7a9f611). Its report is `work/rel62/patches/REVIEW_A62.md` (outside the
tree). **No blocker, high or medium; 2 low, 4 notes.** It rebuilt both images with `release/build_images.sh`: the add-on `5dd35a73…`
with 55,165 B of room, 635 members of which only `etc/mdj_build.txt` and `usr/bin/mdj_player` differ from A61's; the player `8b554982…`,
built twice, identical; v2 equal to its pin. It ran the brick audit and its selftest, and built the deck's tests the gate's way against
A61's deck and the candidate's: A61's `calldip_test`, backspin, transport, scratch, deck, nudge and farjump give byte-identical output.
It ran `calldip_test` on the host, under ASan+UBSan, as 32-bit and as ARMv5 (110 ok; 7 fail on A61's deck), its own mutants, and the
export with its selftest (518 files; the moved and the kept addenda byte-identical in the copies before and after the move).
- **L-1 (low):** the public README's front part still said "ours" twice (`maint/github/overlay/README.md` l.64-65). Fixed: "everything
  this project added", "Nothing this project runs on the unit writes…". The other public documents' "our/we" (SAFETY, `player/README.md`,
  BRINGUP) are outside Q265's wording item: Sander's call.
- **L-2 (low):** §9 cited W61, which the candidate's `docs/DECISIONS.md` lacked. The row was added to the main tree on 2026-12-17
  (701b70a) after the candidate was copied, and the main tree's DECISIONS.md is the one kept when the candidate is applied. §1's
  reference to W59 reworded.
- **N-1 (note, the tests' strength):** the `0` in the three new `mdj_plat_quit(d,0)` calls (l.426, l.461, l.485) is right (the
  render's own, l.1071) but not pinned: a `1` passes every check. It would matter only with SLIP on and not in SLIP PAUSE, when a slip
  scratch's coast is cut by the track's end or the USB stop (CUE would then set the cue at the slip shadow). Recorded, not fixed: a
  [34] case for it is for a later round.
- **N-2 (note):** §9's figures made exact (the live record's size; the developer guide's five "our" on four lines). Fixed.
- **N-3 (note):** the record's head note now says which archive holds which addenda. Fixed.
- **N-4 (note):** the exporter's 2 MiB cap (Q262) is larger than now needed (the largest text file is the new archive, about 1.5 MB).
  Kept: Sander's decision, and harmless (the privacy and library checks read every file).
Every finding concerned wording or the record, but N-1, which is recorded. No code or test changed after the review, so no fresh check
was due (Q69).

## 11. The pins (2026-12-18)
The add-on's pin moved to this candidate's build, `5dd35a731c4ac9bc8b4d692cc2b6860ee568ee8d2c9a095efa80f87e9de0700d` (§7; the review's own build identical, §10): `verify.sh`'s `V3_SHA` and the
text of its leg 128, `docs/RELEASES.md` (A62's add-on CLEARED, A61's row WITHDRAWN), BRINGUP §5, HANDOVER (its state's A61 line, its
status table and §2's room), SAFETY §4, README and AGENTS (the room). Where the handover's history names A61's add-on, the line says it
is withdrawn. v2's pin is unchanged (`e4af1e2f…`). `release/check_pins.py`: PINS CONSISTENT. The release run is #20.

## 12. The release run and the finish (2026-12-18)
The candidate applied to the main tree and pinned (§11), committed as 8a14b82 and not pushed until the finish (the main tree's own
DECISIONS.md kept: W61 came after the candidate's copy). The lock installed on the gate VM from that tree first
(`tools/gatevm/install.sh`: its tests 254 and 76 cases right). Release run #20 on the gate VM, as root through `vm-exclusive gate`, on a
`git archive` of that commit (582 files, equal to the commit's by a hash of every file): its inputs checked (the four arguments and
MDJ_REAL's 52 files), 2026-12-18 01:38:49-03:01:59 UTC (83 minutes), 498 PASS, 0 FAIL, 0 skip, verify exit 0.
`release/build_images.sh` on the VM from the same tree: exit 0, both images byte-identical to their pins (the add-on's initramfs gzip
7,287,681 B, 55,165 B of room). `release/finish_release.sh 20` passed: the clearing log `logs/verify_addon.txt` (498 PASS; the tree's
manifest before and after the run equal, `886088b8…`), the project zip (582 files, under one top folder `mdj/`), and the delivery
`delivery_a62/` with SHA256SUMS (`mdj_addon.gci` `5dd35a73…`, `mdj_instrument_v2.gci` `e4af1e2f…`, `mdj_project.zip` `7eee3b33…`).
Release A62 is cleared.

## 13. Not verified; next
- Not verified: the unit; the CDJ (§1's open question); the through-player sims of the new paths (no sim script reaches a coast or a
  SLIP PAUSE start at these stops: the deck's test only); the app's USB store's own handling of a start or a coast in SLIP PAUSE (no deck
  test runs it; the render ends the start, and PLAY, CUE and a hot cue quit the coast, within a period); the review's N-1 (§10).
- Next: Sander flashes it when convenient (BRINGUP §5; nothing changes in normal play), then the public update (`maint/github/PUBLISH.md`,
  later publications).

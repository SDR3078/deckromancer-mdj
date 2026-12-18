# FINDINGS archive: Addenda 1–57 (closed)

Moved unchanged from `docs/FINDINGS.md` on 2026-11-15 (Sander's decision, `docs/DECISIONS.md` Q66), so that the live
record stays readable: the original findings and Addendum 90 on are in `docs/FINDINGS.md`, Addenda 58–89 in
`docs/FINDINGS-archive-2.md` (since 2026-12-17, Q265). Below are Addenda 1–57 and
the Roadmap between Addenda 3 and 4. A reference to "FINDINGS Addendum N" with N up to 57 anywhere in the project,
code comments included, means this file. Nothing below the line has been edited.

---

# Addendum — rekordbox compatibility (Ghidra pass on `cdmp_next`)

## What's already proven in the stock binary
- **SoundTouch** time-stretch is linked in (`TDStretch`,`RateTransposer`) → real-time
  keylock/master-tempo already runs on this ARMv5 CPU. **FLAC** + TagLib present.
- Persistent library = a bespoke `.dat` index set in `GEMINI/.db/`
  (`Album_DB.dat`,`Artist_DB.dat`,`Path_DB.dat`,`Bpm.dat`,`Playlists.dat`, + `_idx_`/`_pi_`/`_idx_str_`),
  built **by the box itself** ("Device has no DataBase. Perform indexing now?"). The SQLite
  (`/tmp/sdb%d.sqlite`, FTS `search_table`, cols `bpm,offset,duration_in_frames,have_cover,
  absolute_path,sync_path`) is only a transient RAM search index.

## The rekordbox importer: `FUN_0001b928` = `parseAndSaveXmlPoint`
Reversed exactly:
1. On track load, takes the track path, finds the `media` component of its directory, and
   builds a sibling path ending in **`.cross.xml`**.
2. `xmlParseFile` → `xmlXPathEvalExpression("/DJ_PLAYLISTS/COLLECTION/TRACK")`.
3. For each TRACK: reads attribute **`Location`**, URL-decodes `%XX`, normalises `\`→`/`,
   and **matches the track by basename**.
4. On match: `./POSITION_MARK`, reads attrs **`Start`,`End`,`Num`,`Type`**; `Start`(sec,float)
   → sample index; **Type 0 → hot cue** (cap ~4, `local_32c < 5`), **Type 4 → loop**.
5. Does NOT read `<TEMPO>` (no beatgrid import — the box analyses BPM itself). No
   `export.pdb`/`.anlz`/`PIONEER` strings anywhere → stock firmware does **not** read
   Pioneer's binary USB format, only this XML.

Literal constants confirmed: marker `"media"`, filename `".cross.xml"`, XPath
`/DJ_PLAYLISTS/COLLECTION/TRACK`, match attr `Location`, mark attrs `Start/End/Num/Type`,
`Start`→samples via a 44.1k-based factor. Debug tags: `parseAndSaveXmlPoint`.

## Verdict: what "rekordbox compatible" costs
- **Cues/loops, zero firmware change (today):** export a rekordbox XML, rename to
  `.cross.xml`, place relative to the stick's `media` dir, filenames matching Location
  basenames. Imports up to ~4 hot cues + loops. (Exact directory to confirm on hardware.)
  No beatgrid, no waveform import, cue cap ~4 — the box supplies its own BPM/waveform.
- **Full "slot in a CDJ-prepped stick" (pdb+anlz, waveforms, grids, >4 cues):** needs a
  converter. Two sub-options:
  - *Host-side (no reflash):* a PC/Mac tool that reads the rekordbox export
    (XML, or binary `export.pdb`+`.anlz` via Deep Symmetry **crate-digger** / **rekordcrate**)
    and emits `.cross.xml` in the layout `parseAndSaveXmlPoint` expects. Reuses the stock
    player entirely. Same "translation layer" pattern as the CDJ-1000MK3→Mixxx project.
  - *Firmware patch (we own the box via zero-key SB):* extend `parseAndSaveXmlPoint` to also
    parse `<TEMPO>` (beatgrid) and raise the cue cap; or add a real pdb/anlz importer. We have
    the exact function, the SB repack path, and a UART console + SD-boot for safe testing.

## Recommended first build
Host-side rekordbox-XML → `.cross.xml` converter + a correctly-laid-out test stick; verify on
hardware that cues/loops import on stock firmware. Then decide whether grid/>4-cues is worth a
small `parseAndSaveXmlPoint` patch.

---

# Addendum 2 — the repacker (keystone for custom firmware)

`sbv2_pack.py` rebuilds a flashable `.gci` after the decrypted section is modified.
Key insight: the key-dictionary CBC-MAC covers only the **header + section-header
table**, not the section payload, and the wrapped DEK depends only on DEK+KEK+IV — so
a same-size change to the section leaves the whole header and **both key slots
(including the original's secret slot) valid verbatim**. We reuse the recovered DEK,
re-encrypt only the section, and recompute the header SHA-1.

Self-test (`--selftest`) — all pass:
1. **Unmodified repack is byte-for-byte identical to the original** (proves the full
   crypto chain is an exact inverse).
2. A one-byte section edit round-trips through `sbv2_unpack.py`; the ciphertext delta
   is confined to the section and CBC-propagates from the edit to the section end only;
   header / section-header table / key dictionary / trailer unchanged.
3. The edited image still has a valid header SHA-1 and the zero key still unwraps the
   DEK (slot 1).

Structure confirmed while building it: one bootable section (`BTAG @0xB0` with the
LAST flag, data `@0xC0..0xB21A00`), then a 32-byte trailer the boot ROM never reads
(the in-section `JUMP 0x2000` transfers control first). Boots on an **unfused** chip
(the zero-key slot is what the stock image itself uses) — the only assumption left,
and the reason to test on hardware with a recovery path.

## Remaining path to feature firmware
1. **Rootfs rebuild pipeline** (software-provable, no hardware):
   decrypt section → the big `LOAD 0x40008000` payload is the zImage → its gzip is
   `gzip(vmlinux + built-in initramfs cpio)` → decompress, patch the cpio, recompress,
   re-embed in the zImage, fix the zImage/LOAD sizes, `pack()`. End-to-end this turns a
   rootfs change into a flashable image; verify by `unpack` + re-extracting the rootfs.
2. **Open item: the LOAD-command CRC.** The 32-bit `crc` in each LOAD is **not** a
   standard CRC-32 (16 variants tried, no match). Pin it before flashing any payload
   change — try CRC over the 16-padded payload, the elftosb/i.MX word-wise CRC, or
   confirm the ROM ignores it (boot-ROM CRC failures are often non-fatal).
3. **The actual feature.** Either (a) a small **binary patch** to `cdmp_next`'s
   `parseAndSaveXmlPoint` — raise the hot-cue cap (`local_32c < 5`) and add `<TEMPO>`
   beatgrid parsing — which needs no toolchain; or (b) cross-compile new code
   (full pdb/anlz importer, or a replacement player) against the **Freescale LTIB**
   ARMv5TE / glibc-2.5 / ALSA toolchain (reproducible — the image is a stock LTIB BSP).

## Flashing safety (do this before ever writing NAND)
- This build boots from **SD** (`root=/dev/mmcblk0p2`). Test every modified image from an
  **SD card first** — a bad image just doesn't boot; pull the card, no brick.
- Keep the **115200 UART console** (`ttyAM0`) attached for boot logs / a root shell
  (inittab respawns `/bin/sh`).
- Recovery: the i.MX23 ROM has **USB recovery** (SB-over-USB); `kobs-ng` in the rootfs
  writes the NAND boot control block. Confirm the recovery route works *before* touching NAND.
- Only after an SD-booted modified image is proven do you flash NAND via the stock updater.

## New file
- `sbv2_pack.py` — SB v2 repacker + self-test (byte-identical round-trip proven).

---

# Addendum 3 — custom-firmware toolchain COMPLETE (software side)

Two blockers cleared; the full "edit firmware -> flashable .gci" chain now works and is verified.

## LOAD-command CRC — solved
It is the Rockbox `crc.c` CRC-32 (poly 0x04C11DB7, MSB-first, init 0xFFFFFFFF, no
reflect, no final xor) computed over the payload **padded to 16 bytes with the real
padding bytes**. Verified 82/82 LOADs in the stock image. We control the padding on a
replacement, so CRCs for new payloads are computable.

## Boot flow — the whole OS is the initramfs
`/init`->busybox, inittab->`rcS`. No pivot/switch_root: the system **runs entirely from
the initramfs cpio** inside the image. NAND UBIFS (`ubi0:settings`, 2 MiB on mtd1) is
mounted only at `/mnt/settings` for persistent settings — by the **stock app itself** at run
time (`ubiattach` + `mount -t ubifs`; init never mounts it: Addendum 30), so it is absent
while our player runs. All custom code goes in this one image; there is no separate NAND
rootfs to flash.

## Why resizing is forbidden, and the fix
The `LOAD @0x40008000` payload is an **uncompressed vmlinux** with the initramfs gzip at
`__initramfs_start` (0x16AC0); the rest of the kernel follows at fixed link-time
addresses. Resizing the gzip would shift the kernel and require a relink. Instead we keep
the gzip at its **exact original byte length**: compress with **zopfli** (unedited
initramfs: 7,020,750 B vs the 7,342,846 B cap -> **~322 KB headroom**) and zero-pad to the
cap. The vmlinux stays byte-identical except inside the initramfs region -> no relink, no
section resize.

## `initramfs_rebuild.py` — proven end-to-end
section -> vmlinux(LOAD@0x40008000) -> gunzip cpio -> edit (add_files / same-length byte
patches) -> zopfli (<= cap) -> pad -> re-embed -> recompute LOAD CRC -> `sbv2_pack`.
`--demo` adds `/etc/rekordbox_build.txt` and verifies:
  LOAD CRC OK, header SHA-1 OK, zero-key DEK OK, **kernel region byte-identical**, vmlinux
  head byte-identical, new file present; output `.gci` is the SAME size as the stock image.
Independently cross-checked by extracting the repacked image's initramfs with the real
`cpio` tool (injected file intact, `cdmp_next` + libs intact).

Headroom note: ~322 KB *compressed* fits a patched `cdmp_next` + helpers. Bigger additions
(full rekordbox libs) either trim unused initramfs content (NFS/CIFS/dev extras) for room,
or relink the kernel with a larger `__initramfs` (needs the LTIB kernel build).

## Status
DONE (software, verified): decrypt, repack (byte-identical round-trip), LOAD CRC,
initramfs rebuild (same-size, kernel intact). REMAINING before a device test: the hardware
flash itself, gated on SD-boot + UART console + confirmed i.MX23 USB recovery.

---

# Roadmap — FULL rekordbox compatibility incl. analysis (the North Star)

Goal: slot in a real rekordbox/CDJ-prepped USB (`PIONEER/rekordbox/export.pdb` + `.anlz`)
and get library + beatgrids + cues/loops + waveforms. Two halves:

1. **SOURCE — read rekordbox's data** (hardware-free, start now):
   - `export.pdb` (DeviceSQL): tracks, playlists, artists, keys, colors, paths, BPM.
   - ANLZ `.DAT`/`.EXT`: beatgrid (PQTZ), hot/memory cues + loops (PCOB/PCO2), waveform
     preview (PWAV/PWV2) + detail/colour (PWV3/4/5), structure (PSSI).
   - Reference RE: Deep Symmetry **crate-digger** / **rekordcrate** (+ Kaitai schemas),
     or `pyrekordbox`. Pick one; wrap a converter.

2. **SINK — get it into the box** (the crux; needs RE of the box's native format):
   The player stores analysis in its vCase DB ("We have full waveform in vcdb", bpm, grid).
   - *Cues/loops:* already importable via `.cross.xml` (Type 0 cue / Type 4 loop), cap ~4.
   - *Beatgrid + waveform:* NOT importable today -> reverse the box's native storage
     (`Bpm.dat`, the `/Analysis/BeatGrid/Data/FirstBeat` data, the waveform cache in
     `GEMINI/.db/`) by disassembling the functions that WRITE them in `cdmp_next`
     (e.g. `FUN_000d2b0c` touches `Bpm.dat`), then write rekordbox-derived records in
     that format.

   Delivery of the sink logic uses the proven pipeline: either a **host-side converter**
   (writes the vCase `.dat` files onto the stick; no firmware change) or a small **on-box
   helper** injected into the initramfs (runs on USB insert). Lifting the ~4-cue cap and
   adding `<TEMPO>` import is a small `parseAndSaveXmlPoint` binary patch if we go the XML
   route for cues.

## Next task
Reverse the box's native **beatgrid + waveform** storage from `cdmp_next` (the sink
format) — that determines whether full analysis import is a host-side converter (no
reflash) or needs on-box code. In parallel, stand up the pdb/anlz parser (source).

## New files
- `initramfs_rebuild.py` — rootfs edit -> flashable .gci (zopfli, same-size, CRC, verify).
- (LOAD CRC + boot-flow notes above.)

---

# Addendum 4 — rekordbox analysis: sink architecture + source parser

## SOURCE (reading rekordbox analysis) — working
`rb_source.py` (pyrekordbox) parses the per-track ANLZ (`ANLZ0000.DAT/.EXT`) next to
`export.pdb` and normalises:
  - beatgrid  <- PQTZ/PQT2  : {beat 1..4, bpm, time_ms}
  - cues/loops<- PCOB/PCO2  : {kind, num, type, time_ms}  (type 0=cue, 4=loop — same codes cdmp_next uses)
  - waveforms <- PWAV/PWV2/3/4/5 : preview/detail/colour blobs
This is the hardware-free half and is in hand; it needs a real exported USB to run against.

## SINK (the box's native analysis store) — architecture mapped, exact format needs device samples
`cdmp_next` keeps analysis in its "vcdb": the bespoke multi-file DB in `GEMINI/.db/`
(`Album_DB.dat`, `Artist_DB.dat`, `Genre_DB.dat`, `Dir_DB.dat`, `Path_DB.dat`, `Bpm.dat`,
`Playlists.dat` + `_idx_`/`_pi_`/`_idx_str_` indices) plus per-track analysis.
Functions located/decompiled:
  - `FUN_000d2b0c` — DB-file dispatcher (state machine keyed on the `.dat` filenames).
  - `FUN_00040000` — per-track analysis load path; manages a struct with BPM/offset fields
    and a **0xA000 (40 KB) waveform buffer**; branches on "have/haven't bpm/waveform in vcdb".
  - `FUN_0003d2c0` — beatgrid handler for `/Analysis/BeatGrid/Data/FirstBeat`.
  - `FUN_0003e04c` — "We set bpm in db2" (writes BPM); `FUN_0001da40` — waveform build.

### Two key facts that shape the plan
1. **Grid model mismatch.** The box's grid is **constant BPM + one beat offset**
   (`BPMOffset`, `Beat Offset`, `FlagBPMOffset`), not rekordbox's per-beat *variable*
   grid. For constant-tempo tracks the import is exact; variable-tempo grids collapse to
   first-BPM + first-beat (an approximation — honest limitation).
2. **Waveform is a fixed ~40 KB overview** the box normally computes itself. rekordbox's
   preview (400 B) is too coarse and its detail/colour are a different layout, so a
   rekordbox->box waveform conversion is lossy; letting the box compute its own waveform is
   the pragmatic default, with rekordbox-colour as a later nice-to-have.

### Routes to the sink (RE difficulty pushed us toward B/C)
- **A — write the native DB.** Reverse `Album_DB.dat`/`Bpm.dat`/waveform precisely and
  generate them host-side (no reflash). Large, uncertain from a stripped binary; needs
  sample files to validate; the index DBs are a bespoke B-tree.
- **B — patch the reader (preferred).** With full custom-firmware capability, patch the
  load path (`FUN_00040000`/`FUN_0003d2c0`) so cdmp_next reads beatgrid (+ optionally the
  40 KB waveform) from a **simple sidecar we define**, derived from `rb_source.py`. We own
  the format; bounded work; reuses the proven pipeline.
- **C — hybrid (fastest to "good").** Let the box index normally (library + its own
  BPM/waveform — works today), and **override** only grid + cues from rekordbox: cues via
  `.cross.xml` (raise the ~4 cap with a `parseAndSaveXmlPoint` byte-patch), grid via a small
  reader patch or by writing just `Bpm.dat` if its format proves simple.

### What would unblock the exact sink format
A sample **`GEMINI/.db/`** from an MDJ-900 that has indexed a stick (and, ideally, the same
tracks exported from rekordbox) — that lets me diff real records and finish/validate
`Bpm.dat` + the waveform layout, and confirm the in-memory struct offsets for the reader
patch. From the binary alone the architecture is clear but the byte-exact format isn't.

## Honest scope
Full rekordbox analysis compat is a multi-step build. Done: firmware toolchain (verified),
source parser (pyrekordbox), sink architecture + target functions. Next, in order:
(1) get a device `GEMINI/.db/` sample; (2) finalise the sink route (B or C) — likely a small
cdmp_next reader patch for grid + a `.cross.xml` cue-cap patch; (3) write the
rb_source -> sidecar/Bpm.dat converter; (4) inject via `initramfs_rebuild.py`; (5) test via
SD-boot + UART before any NAND flash.

## New file
- `rb_source.py` — rekordbox ANLZ -> normalised beatgrid/cues/waveform (the source half).

---

# Addendum 5 — cue layer shipped; grid/waveform scoped

## Cue/loop import — DONE
- `cross_xml.py`: rekordbox cues/loops -> `.cross.xml` (schema verified against
  `parseAndSaveXmlPoint`). Works on **stock firmware** today, no reflash.
- Cue-cap patch located exactly: file offset **0x13d7c** in `cdmp_next`,
  `cmp r3,#4` (`e3530004`) + `ble` — raise the immediate to raise the cap. Unique 12-byte
  window `34309de5 040053e3 150000da`. Applied 4->8 through `initramfs_rebuild.py` and
  verified (CRC/SHA-1/key/kernel-identical/patched-bytes all OK), output same size as stock.
  Caveat: safe max depends on the deck's cue-array size + usable hot-cue slots on the
  MDJ-900 — verify on device before going high (overflow could corrupt the deck struct).
- Cue time base: the box clocks cue positions as `Start_sec x 75 x 4` = **300 units/sec**
  (CD frames x4) — CDJ heritage.

## Beatgrid import — designed, needs a little more RE + a code-cave
Approach: patch `parseAndSaveXmlPoint` to also evaluate `./TEMPO` on the matched TRACK,
read `Inizio`(first-beat sec)+`Bpm`, and set the deck's BPM + beat-offset. This reuses the
load-time path and the box's own grid store (BPM+offset), so NO native-DB RE is needed.
Blockers: (1) find the deck-struct offsets for BPM/beat-offset (more Ghidra — the same
struct `FUN_00040000` manipulates); (2) adding an XPath+parse routine is more than an
in-place tweak, so place it in a **.text code-cave** (inter-function padding) and redirect a
branch. Both feasible; needs hardware iteration. Limitation: box grid is constant-BPM, so
variable rekordbox grids collapse to first-BPM+first-beat.

## Waveform + full library — need device samples
Box waveform = fixed ~40 KB overview it computes itself; rekordbox's is a lossy-to-convert
different layout -> pragmatic default: let the box draw its own. Full library/browse from
`export.pdb` would need the native `.dat` DB format (device samples) OR is unnecessary since
the box indexes the stick itself.

## Where "do all" stands
Shipped (software-verified): full firmware toolchain; source parser; **cue/loop import**
(stock-fw converter + cap patch). Next, in order: (1) Ghidra — deck BPM/offset offsets +
pick a code-cave -> the `<TEMPO>` grid patch; (2) grid converter (`rb_source` emits `<TEMPO>`
into `.cross.xml`); (3) device bring-up (SD-boot + UART) to test the grid patch; (4) decide
waveform/library scope once a `GEMINI/.db/` sample exists. Increasingly the remaining work
needs the device in the loop (samples + test), not just software.

## New files
- `cross_xml.py` — rekordbox cues/loops -> `.cross.xml` (stock-firmware cue import).

---

# Addendum 6 — THE LINCHPIN: does the updater accept modified images? YES.

Reversed `cdmp_next`'s USB-stick update path end to end. The complete gate:
- Detector `FUN_0007d1f4`: runs `ls "<stick>"|grep cdmpnext_update|grep .gci > /fblist.txt`,
  then for each listed file calls `FUN_0007d120`.
- Per-file validator `FUN_0007d120`: **only `open()`s the file and `stat`s it for the mtime**
  (shown as the update date). No md5, no checksum, no content/format check. Returns 1 if it opens.
- Orchestrator `FUN_0001361c`: shows "Current version" (mtime of the installed `/usr/bin/date_update`)
  and "New update found Date: <file mtime>" — **display only, no comparison**. On confirm calls the flasher.
- Flasher `FUN_0007cfa4`: `open()` the file, then `system("kobs-ng update -v -0 -d <file>")`, reboot.

**Conclusion: there is NO signature, NO version/anti-downgrade check, and NO md5 on the
USB-stick path.** The `md5sum`/`md5_update.txt` strings belong to a separate
receive-over-protocol channel (`received_update.gci`, `FUN_0007dea8`), not this path. The
only format validation is kobs-ng (NAND boot-block install) + the i.MX23 ROM (SB CBC-MAC
with the chip's zero OTP key) — both of which our byte-exact zero-key repacks pass.

**Therefore every custom image we build WILL flash** via the stock updater, provided:
1. it is named to contain `cdmpnext_update` and `.gci` (e.g. `cdmpnext_update_6.10.gci`), and
2. it is a valid SB bootstream (ours are — verified byte-identical repack).

### Risk picture, updated
The single biggest unknown ("will the platform even accept modified firmware?") is RESOLVED
in our favour. Remaining gates are now only: (a) having the unit; (b) on-device dynamic
analysis to pin the deck BPM/beat-offset for the `<TEMPO>` grid patch; (c) the Freescale LTIB
ARMv5 toolchain for the fully-native pdb/anlz reader. None of these threaten the approach —
they're work, not walls.

### Bonus
There is a second update channel that receives firmware over a protocol into
`received_update.gci` and md5-checks it — a potential no-menu update path (worth a look
later), but unnecessary: the USB-stick path is open.

---

# Addendum 7 — native-reader toolchain stood up and PROVEN

Modern glibc cross-compilers are unusable for this target: a static binary wants kernel
>= 3.2 and a dynamic one needs GLIBC_2.34, but the device is kernel 2.6.31 / glibc 2.5.
Solution: **musl via Zig** (`pip install ziglang`), which builds tiny static ARMv5 binaries
with a low kernel floor.

Proven in the sandbox:
- `python3 -m ziglang cc -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static` produces an
  **ELF ARM EABI5, soft-float, `Tag_CPU_name: "arm926ej-s"`, Tag_CPU_arch v5TE, fully static**
  binary — exactly the i.MX23 CPU, ~22-30 KB, no glibc/loader/kernel-version dependency.
- It **runs correctly under qemu-arm** (so the whole reader is developed/tested on x86 first).
- ARMv5 has no native atomics -> a 20-line asm-labelled `__sync_*` shim satisfies the linker
  (single-threaded helper, so non-atomic is correct). See `native/atomics.c`.

Native reader demo (`native/anlz_read.c`): parses a rekordbox ANLZ `PQTZ` beatgrid and emits
a `cdmp_next`-compatible `.cross.xml` with `<TEMPO Inizio Bpm .../>` (and POSITION_MARK cue
code in place). Built for ARMv5, run under qemu on a pyrekordbox-validated synthetic file:
extracted 8 beats @128.00 BPM with correct ms times and wrote correct XML.

**So the fully-native path is viable end-to-end in software.** Remaining: complete the pdb
(library) parser + the exact PCPT cue layout — best done against a **real rekordbox export**
(which Sander can produce from his own library now, no MDJ needed) — then the on-device
deploy + the grid integration (either the `<TEMPO>` reader patch to `parseAndSaveXmlPoint`,
or writing the box's native grid store once a `GEMINI/.db` sample pins its format).

## New files
- `native/anlz_read.c` — ARMv5 rekordbox ANLZ reader (beatgrid -> .cross.xml); cue code included.
- `native/atomics.c` — ARMv5 `__sync_*` shim.
- `native/mkanlz.py` — synthetic ANLZ generator (pyrekordbox-cross-checked).
- `native/anlz_read.armv5` — the built ARM926EJ-S binary (runs under qemu-arm).

---

# Addendum 8 — native reader COMPLETE, validated on real rekordbox data

Tested `native/anlz_read.c` (ARM926EJ-S musl static, ~31 KB, run under qemu) against a real
rekordbox USB export (`export.pdb` + 3 tracks' `ANLZ0000.DAT/.EXT`). Results:
- **Beatgrid (PQTZ)**: exact match to pyrekordbox (e.g. 850 beats, beat1 @122.00 BPM t=210ms...).
  Real analysed BPMs recovered (122.00, 110.12, 129.01).
- **Cues/loops (PCOB/PCO2 -> PCPT)**: real field layout confirmed — hot_cue@+0x0c, type u8@+0x1c
  (1=cue, 2=loop), time@+0x20, loop_time@+0x24. Correctly emits `Type=0` cue vs `Type=4` loop(+End).
- **Path (PPTH, UTF-16BE)**: the on-stick `/Contents/.../NN Title.mp3` path -> `Location`, so
  cdmp_next matches by basename. No pdb parse needed for grid+cue import.
Emits one combined `.cross.xml` for N tracks (see `native/example_output.cross.xml`).

`export.pdb` is classic DeviceSQL (page 0x1000, 20 tables) — pyrekordbox doesn't read it, but
we don't need it: on-device, `find /tmp/0/PIONEER/USBANLZ -name '*.DAT' | xargs anlz_read
/tmp/0/<place>/.cross.xml` enumerates everything (PPTH self-describes each track).

## What remains (all device-side, needs the MDJ-500)
1. **Deploy + trigger**: an rc.local watcher (or cdmp_next hook) that runs `anlz_read` over the
   stick's USBANLZ on insert, writing `.cross.xml` where cdmp_next looks.
2. **`.cross.xml` placement**: `parseAndSaveXmlPoint` builds the path from the loaded track's dir
   via a "media" marker — confirm the exact location on a real mounted stick (rekordbox uses
   `/Contents/`, not `media`), then place accordingly. Verify cue/loop import on stock fw.
3. **Grid import**: cues/loops import on STOCK firmware (once placement is right); the `<TEMPO>`
   beatgrid needs the small `parseAndSaveXmlPoint` patch (deck BPM/offset write — pin via the
   on-device syslog dump).

## Files
- `native/anlz_read.c` + `native/anlz_read.armv5` — the validated reader.
- `native/example_output.cross.xml` — real 3-track output.

---

# Addendum 9 — full SOURCE-side converter complete (all validated on real data)

Three pieces, all tested against the real rekordbox export (export.pdb + 3 ANLZ):

1. **Library (`native/pdb_read.py`)** — DeviceSQL parser. Extracted **178 tracks** with
   correct id, BPM (81.92, 86.01, ...), title, duration, audio `file_path`, and the per-track
   `analyze_path` (`/PIONEER/USBANLZ/.../ANLZ0000.DAT`) — i.e. the clean track->analysis->audio
   map. String format (short odd-prefix / long 0x40/0x90) and the end-of-page row index
   (groups of 16, 0x24 stride, presence bitmask) decoded. (A few long-format audio paths need
   the 0x40 path finished; metadata/anlz map is solid.)

2. **Grid + cues (`native/anlz_read.c`, ARMv5)** — validated earlier: exact beatgrid + cue/loop
   -> `.cross.xml`.

3. **Waveforms (characterized, extraction working)**:
   - PWAV preview: 400 bytes, height=low5 / whiteness=high3 (rendered a correct shape).
   - PWV3 detail: 1 byte/half-frame, ~150/s (62671 entries = 418 s, matches track len).
   - PWV4 colour preview: 6 B/entry; PWV5 colour detail: 2 B/entry.
   Extraction is done; CONVERSION to the box's ~40 KB format is device-gated (need the box
   waveform format from a GEMINI/.db sample or the cdmp_next draw code).

Full converter flow (host, or ported to C on-device): parse pdb -> for each track read its
ANLZ (grid+cues, later waveform) -> emit one combined `.cross.xml` (+ later vCase DB / waveform).

## Status — software side is essentially complete; everything left is device-gated
Built & validated in software: firmware decrypt/repack, updater-accepts-custom (RE'd),
instrumentation image, ARMv5 toolchain, ANLZ reader (grid+cues), pdb library reader, waveform
extraction. Remaining, all needing the MDJ-500:
- Deploy/trigger the converter on USB-insert; pin the `.cross.xml` placement (the "media"
  marker vs rekordbox `/Contents/`); verify cue/loop import on stock fw.
- `<TEMPO>` grid patch to `parseAndSaveXmlPoint` (deck BPM/offset field via on-device syslog).
- Library browse: write the vCase `.dat` DB (reverse its format from a GEMINI/.db sample) or
  patch the browser.
- Waveform: convert rekordbox -> box 40 KB format (needs box format) and/or patch the draw.

## New file
- `native/pdb_read.py` — rekordbox DeviceSQL export.pdb library parser (178 tracks on real data).

---

# Addendum 10 — decompiling the write path: grid import needs NO patch

Decompiling the analysis-write/load functions in `cdmp_next` surfaced a second built-in
sidecar reader, which changes the grid plan.

## `parseAndSaveXmlInfo` (`FUN_0003d2c0`) — built-in beatgrid import
Parallel to `parseAndSaveXmlPoint` (cues), the box also reads a **Gemini-schema** sidecar:
- file: `<prefix>analysis/<basename>.analysis` (same "media"-marker placement as `.cross.xml`)
- `/Analysis/Info` attribute **`Tempo`** (BPM) and `/Analysis/BeatGrid/Data/FirstBeat`
  attribute **`Position`** (first-beat, seconds). Two floats, via libxml2 XPath.
Called from the analysis-load path (`FUN_0003f4a8`, the "haven't ... in vcdb" branch).

**So the beatgrid imports from a sidecar on STOCK firmware — the `parseAndSaveXmlPoint`
binary patch I'd planned is NOT needed.** We just emit, per track:
```xml
<Analysis>
  <Info Tempo="122.00"/>
  <BeatGrid><Data><FirstBeat Position="0.210"/></Data></BeatGrid>
</Analysis>
```
(Validated: generated correct `.analysis` for all 3 real tracks — see
`native/example_sidecars/`.) So the full rekordbox import — **cues/loops (`.cross.xml`) AND
beatgrid (`.analysis`) — can work with no firmware modification at all**, just sidecar files.

## Still device-gated
- **Placement**: the "media" marker vs the rekordbox `/Contents/` layout — where exactly these
  sidecars sit on a mounted stick. Confirm on hardware.
- **Precedence**: `.analysis`/`.cross.xml` are read on the "not in vcdb" branch, so if the box
  indexes the stick and stores its own BPM, that may win. May need to suppress indexing or
  confirm sidecar precedence. Device test.
- **`FirstBeat Position` units** (assumed seconds): confirm on hardware.

## vCase `.dat` record layout (from `FUN_0003e04c`/`FUN_000d2b60`)
In-memory analysis records are **0x260 (608) bytes** each, up to **0x38 (56) beat/BPM
segments** per track (so the *storage* isn't strictly single-BPM — the playback engine is the
constant-tempo limiter, not the format). The `.dat` writer is a large indexing state machine;
the exact on-disk record layout is still best confirmed against a real `GEMINI/.db` sample,
but it's only needed for **library browse** now — grid+cues no longer require it.

## Net effect on the plan
Grid + cues: **no firmware patch** — generate sidecars (done, validated on real data), then
confirm placement/precedence on the MDJ-500. Only library browse and rekordbox waveforms still
want firmware work (and a `GEMINI/.db` sample). The riskiest item (binary-patching the deck
tempo field) is off the critical path.

## New files
- `native/example_sidecars/[track A's file name].analysis` — Gemini-schema grid sidecar (real track).
- `native/example_sidecars/combined.cross.xml` — rekordbox cues/loops (real tracks).

---

# Addendum 11 — control-surface ABI fully reversed (the foundation of a replacement player)

Pivot: Sander wants a from-scratch, high-quality player as close to Pioneer pro players as
the hardware allows, with his own UI — replacing `cdmp_next` rather than patching it.
First gate = how the box's inputs/outputs are exposed. Answered completely, in software.

## The driver: `/modexample.ko` IS the control surface
The mis-named `modexample.ko` in the initramfs is the real driver: `description=CDMP Next
Driver`, `author=GCI`, **`license=GPL`**, built 2020-12-14, **unstripped** (122 functions,
114 data symbols) — so the ABI below is read from symbols + disassembly, not guessed.
One driver for the whole line: `unit_type_get()` branches on 1/5/9/13 (MDJ-500/600/900/1000).

Hardware map: jog = i.MX23 **rotary-encoder** block (`rotarya/b_irq_handler`); pots/knobs =
**LRADC** via mux (`pot_init`, `lradc_irq_handler`, Schmitt `trig_value` + averaging);
buttons = GPIO scan (`keyboard_init/read`, timers); VFD + ring LEDs + LCD init = **SPI**;
LCD = **LCDIF @0xF0030000** (mmap'd by device3, double-buffered).

Five chrdevs (`register_chrdev(0,"cdmp_drv",fops1..5)`, dynamic majors → `/dev/keyb`,
`/dev/vfd`, `/dev/fbuf`, `/dev/hid`, `/dev/wheel`):
- **device1 = `/dev/keyb` "main drv": read exactly 43 B** = the full input record
  (keys[3] u32 bitmasks @0, pitch u32 @12, browse-encoder delta s16 @16, eject/shift/touch
  u16 @30/32/34, knobs u8 @37-39, **JOG delta s16 @41**). Jog/rotary are read-and-clear
  deltas (`wheel_getacc` returns `Cnt`, zeroes it). **Write exactly 14 B** = LED bitmap
  (+usb-mux). ioctls: LED set, slip-blink start/stop/adjust, usb-mux, recovery mode, audio
  DAC fix/ext-mute, eth reset, touch, sata-usb-bridge reset (0x4004F000..DE00).
- **device2 = `/dev/vfd`**: 4 B → jog **ring LEDs** (`set_round_led 0x24/0x25` →
  `apply_round_leds`); 8 B → VFD command (`spi_send_vfd_cmd12`); unit-type aware.
- **device3 = `/dev/fbuf`**: mmap of the LCDIF/framebuffer; `/dev/fb0` (480x272, see Addendum 19) is
  the standard alternative.
- **device4** "supervisor": 4 B read = long-eject state. **device5 = `/dev/wheel`**: scratch
  path (`wheel_getacc_scratch` 1.9 KB velocity algo, 8-entry FIFO, "fastScretch").

Full spec: **`HARDWARE-ABI.md`**.

## Player input layer — written and validated
`player/mdj_input.h` (43-byte decoder) + `player/mdj_input_test.c`, built as a 23 KB
ARMv5 musl-static binary (`mdj_input_test.armv5`) and validated natively on a synthetic
driver stream (idle / jog +5 / button / jog -3 + touch all decode exactly). On the unit:
`mdj_input_test /dev/keyb` prints live decoded input — the first thing to run.

## What this unlocks
The replacement player needs **no kernel work**: keep the GPL driver, drop `cdmp_next`.
Inputs = `read(/dev/keyb,43)` at a few hundred Hz; outputs = `write(/dev/keyb,14)` LEDs,
`/dev/vfd` ring+VFD, `/dev/fb0` display; audio = ALSA. Remaining device-side unknowns are
small and empirical: node↔major map, button bit order, LED bit order, VFD glyph protocol.

## New files
- `HARDWARE-ABI.md` — the control-surface spec.
- `player/mdj_input.h`, `player/mdj_input_test.c`, `player/mdj_input_test.armv5`.

---

# Addendum 12 — "hello deck": the replacement player's core, built and verified

Built the first end-to-end slice of the from-scratch player (`player/`), targeting the
MDJ-500 directly (ARM926EJ-S, musl-static, FPU-less-safe):
- **Display**: `/dev/fb0` is the standard **mxsfb** driver (480x272 RGB565, panel entry "lms430" — Addendum 19; with a
  650/non-650 branch); RGB565 fbdev layer + double-buffer pan written (`mdj_fb.h`).
- **Audio**: MXS ADC/DAC ASoC codec = `/dev/snd/pcmC?D0p` (card 1 on the unit, picked by name — Addendum 38), S16_LE 44.1k. Implemented via
  **raw kernel PCM ioctls** (no alsa-lib: the device's libasound 1.0.18 is glibc-2.5-linked,
  our binary is musl) + lock-free SPSC ring (`mdj_audio.h`). Note: cdmp_next is 44.1k-only
  ("not 44100 Hz... not supported") — our resampling engine already removes that limit.
- **Engine** (`mdj_engine.h`): 32.32 fixed-point playback clock; **variable beatgrid** as
  per-beat (frame,bpm) anchors with phase re-anchored at each beat (rekordbox/CDJ-faithful —
  what cdmp_next structurally cannot do); 4-tap Catmull-Rom Q15 resampler; pitch x jog
  rate modulation; cue frame; `next_beat` for quantize/loop.
- **Verified on x86 sim** with a synthetic 440 Hz + 128-BPM click track: measured pitch
  exact in every segment (0/+8/-8%/jog1.5x -> 439.9/475.1/404.7/659.9 Hz, -0.02% = FFT bin),
  and beat clicks map onto the grid within **1.2 ms** across all rate changes -> the clock's
  position accounting is sample-accurate (what sync/quantize/cue precision rest on).
- **Soft-float audit**: engine object links no `__aeabi_` FP helpers (only integer div in
  grid math) -> full speed on the FPU-less core.
- `hello_deck.armv5` = **129 KB stripped**; `mdj_input_test.armv5` 23 KB.

Device-side unknowns are now small + empirical (button bit map, ALSA index, LCD init via
SPI vs plain fbdev, fader raw range). First-run procedure in `player/README.md`.

## Files
- `player/` — mdj_input.h, mdj_engine.h, mdj_audio.h, mdj_fb.h, hello_deck.c,
  mdj_input_test.c, dr_flac.h, atomics.c, hello_deck.armv5, mdj_input_test.armv5, README.md

---

# Addendum 13 — deck logic + keylock: built and verified (the player's engine is real)

## Deck logic (`player/mdj_deck.h`) — 18/18 CDJ-semantics tests pass (`deck_test.c`)
Cue (set-on-pause w/ quantize snap, back-cue, **cue stutter** on hold), 8 hot cues (store /
jump+play / shift-delete), auto-loop N beats + manual IN/OUT, both quantized, loop wrap /
halve / double / exit, **slip mode** (shadow clock; exiting a loop lands exactly where the
track would have been — verified to the frame), jog model: **nudge** (not touched: transient
rate offset proportional to tick rate, decays to 1.0x) and **vinyl scratch** (touched: platter
velocity drives the rate — stop holds dead, reverse rewinds, release resumes; nominal platter
speed = 1.0x). Engine clock made signed (reverse / hold). One real bug found by the tests
(scratch grab lag on touch) and fixed: velocity snaps on the touch transition like a CDJ.

## Keylock / master tempo (`player/mdj_keylock.h`) — integer WSOLA
Textbook WSOLA (fixed output hop Ha=30 ms, frame N=40 ms, ±12 ms search, signed normalised
cross-correlation on decimated mono, Q15 crossfade). Measured:
- identity (r=1.00): near-perfect copy (0.003 rms)
- tones at ±8% / ±16%: pitch held at **exactly 440.00 / 1320.00 Hz**, artifact SNR **~38 dB**
- music (kicks+hats+chord stabs @126 BPM): every chord partial unchanged (221/261/329/439),
  beat spacing scales exactly (441.6 ms vs 440.9 expected at +8%; 529.6 vs 529.1 at -10%),
  ~3 ms transient jitter
- cost ~1-1.4% realtime on x86 -> low single-digit % on the ARM926 (cdmp_next's SoundTouch
  proves the budget); **integer-only hot path** (soft-float audit: no FP helpers).
Debugging history worth keeping: first version wobbled because the correlation score
squared away the sign (anti-phase splices ranked as matches) — fixed with signed c/sqrt(e).

Both test binaries also cross-compile for ARMv5 (`deck_test.armv5`, `keylock_test.armv5`),
so the identical tests can be re-run ON the MDJ-500 to confirm behaviour + timing there.

## Engine status
clock ✓ · variable grid ✓ · resampler ✓ · cue/hot/loop/quantize ✓ · slip ✓ · nudge/scratch ✓ ·
keylock ✓ (all software-verified). Not yet: keylock wired into hello_deck's audio path
(trivial), browse UI from export.pdb, colour waveforms, VFD/LED output, LCD polish.

---

# Addendum 14 — UI + library layer: colour waveforms and browser, from Sander's real data

## Colour waveforms (`player/mdj_wave.h`)
Parses the rekordbox waveform tags from the per-track ANLZ (.EXT): **PWV5** colour detail
(u16/entry: r=15-13, g=12-10, b=9-7, height=6-2, ~150 entries/s), PWV4 colour preview, PWV3/
PWAV mono fallback — formats confirmed on the real file (62,671 PWV5 entries for "[track A's file name]").
Draws CDJ-style: scrolling **colour detail** around the playhead with beat ticks (tall = downbeat)
and a full-track **colour overview** with played region dimmed, cue marker, loop region,
playhead. Rendered from the real track into `player/deck_screen.png` (320x240 upscaled) — it
looks like a CDJ deck screen. All integer.

## Library + browser (`player/mdj_library.h`)
C port of the DeviceSQL parser, run on the real `export.pdb`: **178 tracks** (matches the
Python reference exactly), now also resolving **the artists, albums and keys** into each
track ([an artist], [an artist], [an artist], [an artist], [an artist]... with correct BPMs). Sort by
title/artist/BPM; CDJ-ish list UI with highlight, rendered to `player/browse_screen.png`.
(Font is 5x7 caps-only for now -> lowercase/punctuation dropped on screen; a font upgrade.)

## Keylock wired into the deck
`mdj_deck_render` now has a **master tempo** mode: clock runs at 1.0x (jog nudge still
applies), the WSOLA stretcher consumes `pitch` source frames per output frame. Verified:
+8% master tempo -> output pitch **440.00 Hz** exactly, source consumption 1.08x. Scratching
bypasses keylock (CDJ behaviour). Full deck suite still 18/18 after the wiring.

## Build state (all ARM926EJ-S musl-static, integer-only audited)
hello_deck 129 KB · deck_test 39 KB · keylock_test 56 KB · ui_test · mdj_input_test 23 KB.
The player now has: input, clock, variable grid, resampler, cue/hot/loop/quantize, slip,
nudge/scratch, keylock, colour waveforms, library browser, fb UI, raw-ALSA out.

## Not yet
A real font (lowercase/punctuation), VFD + LED output drivers (ABI known), playlists/key
browsing, pitch-range/sync/BPM-display polish, settings/persistence, and — the big one —
**running on the MDJ-500**. Everything above is sim-verified; nothing is hardware-verified.

---

# Addendum 15 — waveform colour semantics, checked against the authoritative sources

Sander asked what the colours mean and whether the rendering is right. Verified against
Deep Symmetry's analysis-file spec and DJ-community references, not inferred:

- **RGB waveform (PWV5/PWV4, what these exports contain):** colour = **frequency band**, not
  loudness — **red = low (bass), green = mid, blue = high**; **loudness = height** from the centre
  line. Blends carry meaning: kick = red, bass+mid = orange/yellow, hats/cymbals = blue, full
  spectrum = white. PWV5 bit layout confirmed: bits 15-13 red, 12-10 green, 9-7 blue, 6-2 height
  (3-bit band intensities, 5-bit height, 150 entries/s).
- **Rendering fix applied:** I had mapped the 3-bit channels linearly (`x36`), which made quiet
  bassy columns dark red. rekordbox/CDJ draw the colour SATURATED (normalised to the dominant
  band) and let height carry energy — now a bass-only column is pure red regardless of level.
  Re-rendered `player/deck_screen.png`: kicks red, body orange/pink, highs blue, busy = white.
- **3-Band waveform (the modern CDJ-3000 / rekordbox-6 default: low = dark blue, mid = amber,
  high = white, drawn on one axis with white on top):** stored in **PWV6/PWV7**, 3 bytes/entry in
  **mid, high, low** order with a non-linear scale. **Not present in Sander's exports** (only
  PWV3/PWV4/PWV5) — rekordbox writes it for 3-band-capable targets / the `.2EX` file. So for
  these sticks the faithful render is RGB; 3-band can't be synthesised from RGB. The renderer
  should support PWV7 when a stick carries it (CDJ-3000-style export), as a selectable mode.
- The classic single-colour blue waveform (PWAV/PWV3: height + "whiteness") is also supported
  as fallback.

Sources: Deep Symmetry anlz spec (djl-analysis.deepsymmetry.org/rekordbox-export-analysis/anlz.html),
deejayplaza.com colour-waveform article, Pioneer DJ forum thread on waveform colours.

---

# Addendum 16 — real typography + output layer

- **Fonts**: replaced the caps-only 5x7 with **Spleen** (BSD-2) bitmap fonts converted from BDF to
  C tables (`mdj_fonts.h`): 6x12 (lists/secondary), 8x16 (titles), 16x32 (BPM/time). Full ASCII
  incl. lowercase + punctuation; renderer with clipping + right-align in `mdj_fb.h`. Deck screen
  and browser re-rendered (`player/deck_screen.png`, `browse_screen.png`): big CDJ-style BPM/time,
  readable titles (two of the owner's titles, as the browser showed them), 3-column browse.
- **Outputs** (`mdj_output.h`): button-LED bitmap (14-byte write to /dev/keyb), jog **ring LEDs**
  (4-byte write to /dev/vfd), VFD 8-byte command frames, slip-blink via the driver's ioctls
  (0x4004FC00/FD00/F700) — all per the reversed ABI. Logical LED ids with a placeholder
  byte/bit table; **`mdj_output_test.armv5` walks every bit (400 ms each) and the ring values so
  the real mapping is read off the unit in a minute** and pasted into `mdj_led_pos[]`.
- 3-band waveform (PWV6/PWV7) renderer is pending Sander's `.2EX` files (in his export, not yet
  sent); plan: fit the non-linear height scale by correlating against the matching .EXT RGB data.
- Deck suite still 18/18. All binaries cross-built: hello_deck, ui_test, mdj_output_test, tests.

---

# Addendum 17 — waveform resolution: peak-aggregated zoom + on-box hi-res analysis

**Question: can the waveform be higher-res?** Yes, on two axes.

1. **The data was never the limit, the renderer was.** PWV5 is 150 entries/s (6.7 ms). The first
   `mdj_wave_draw_detail` point-sampled one entry per pixel column and discarded the rest, so a
   6 s window across 320 px showed 320 of 900 entries. Rewritten: each column now aggregates
   **every** entry in its time range (peak height, colour of the loudest entry), and the window is
   a `span_ms` zoom parameter like the CDJ zoom levels (8 s / 4 s / 2 s / 1 s). At 2.13 s across
   320 px every pixel is exactly one rekordbox entry — the native resolution of the export.
   Rendered from the real "[track A's file name]" .EXT at 8/4/2 s: `player/zoom_compare.png`. Columns are
   filled bars with a brighter 3/4-height core (CDJ look). The window is clamped so it never
   drops below one entry per column of the best available source (rekordbox data: 2.13 s).

2. **Beyond the export: the box computes its own waveform** (`player/mdj_analyze.h`), from the
   decoded PCM, at any rate (600/s = 4x rekordbox, 1500/s = 10x). Per entry: peak |mono| and
   RMS of three bands — low = 2nd-order Butterworth LP @200 Hz, high = HP @2.5 kHz, mid = the
   energy left over (no third filter). Integer per-sample path: two DF1 biquads with Q28
   coefficients, **Q12 filter states** (integer-rounded feedback in a 200 Hz biquad, whose
   1+a1+a2 ~ 4e-4, carried a DC limit cycle of ~500 LSB through silence — the Q12 states fixed
   it), 64-bit accumulators. On ARMv5 the loop compiles to 13 SMLAL/SMULL and no library
   calls (the 4 `__aeabi_uldivmod` are per entry, not per sample): ~60 cycles/sample
   ≈ 0.6 % of the 454 MHz core at 44.1 kHz. The cost of hi-res is the decode, not the analysis.
   Entries are 4 bytes `[peak][low][mid][high]` (linear 0..255): 600/s ⇒ 2.4 kB/s ⇒ ~0.7 MB
   for a 5-min track. Entry boundaries are `(k*rate)/per_sec` in integers: no drift.
   - **Self-test** (`hires_test --selftest`): pure tones through the integer filters match the
     double-precision design within 1 %: 50 Hz → low 1.00; 200 Hz → 0.71/0.71 (-3 dB crossover);
     1 kHz → mid 0.99; 2.5 kHz → 0.71/0.71; 8 kHz → high 1.00.
   - **Progressive fill**: `mdj_wave_t.hr` points at the analyser; `out_n` (entries completed)
     is published after the entry bytes (compiler barrier, SPSC). The detail renderer uses the
     hi-res data for every column whose time range is already analysed and the rekordbox data
     elsewhere, so the picture sharpens behind a background pass with the rekordbox waveform
     visible from the first frame — like a CDJ loading an unanalysed track.
   - Colour: bands sqrt-compressed then normalised to the dominant band (same rule as the PWV5
     path) so bass+mid reads orange rather than pure red. 8-bit band precision vs rekordbox's
     3-bit, so hues are slightly smoother than the exported ones.
   - `player/hires_compare.png`: synthetic test track, same playhead, 150/s vs 600/s at 2 s and
     1 s zoom, 1500/s at 0.5 s, and the progressive-fill case (hi-res left of 60 %, rekordbox
     grade right of it). At 0.5 s the individual cycles of the kick's sine become visible, as
     on a CDJ-3000 at maximum zoom.
   - Real-track check of (1) with Sander's data: `deck_screen.png` re-rendered at ZOOM 4 s.
- **Real PWV5 heights are dynamic, not compressed**: in "[track A's file name]" 60–62 s the kick ramps
  1 → 20–29 and decays to 1–5 within ~40 entries (0.27 s); histogram: 10 % of entries at 0,
  50 % below 5, 31 reached by 0.06 %. So a linear peak mapping (what `mdj_analyze` stores)
  is the right height curve; no extra compression at render time.
- **Where the on-box pass runs** (player design): a second, low-priority decoder instance walks
  the file from the start at load and feeds `mdj_anl_push`; the playback decoder is separate
  (streaming window — a full S16 decode of a 10-min track is ~105 MB and does not fit RAM).
  FLAC/WAV decode is cheap; **MP3 needs a fixed-point decoder**. The stock firmware ships
  **Freescale's `lib_mp3_dec_arm9_elinux.so`** (95 KB, `/mnt/temp/`, MP3D_*/MP2D_* API,
  the i.MX fsl-mm-codec MP3 decoder) — glibc-2.5-linked, so not loadable from our musl-static
  binary; use **libmad** (fixed point, GPL, Rockbox-proven on ARM9; est. 15–20x realtime at
  454 MHz ⇒ a 5-min track fully analysed in ~15–20 s, far ahead of the playhead).
- Alternative with zero box cost: the laptop-side converter writes the same 4-byte entries as a
  sidecar at any rate; the loader fills `mdj_anl_t.out` directly and sets `out_n`.
- Build state: `hires_test.armv5` (124 KB, musl static, integer per-sample path; coefficient
  setup uses soft-float once at init). `ui_test.armv5` rebuilt against the new `mdj_wave.h`.

**Decision (Sander, 2026-10-08): the waveform comes from the rekordbox export; no on-box
analysis.** The analyser is parked in `player/optional/` (`mdj_analyze.h`, `hires_test.*`,
`hires_compare.png`) and only compiles in with `-DMDJ_WAVE_HIRES -Ioptional`; the default build
contains none of it (`ui_test.armv5` 51 KB, no libm). What the box does per frame with
rekordbox data: detail strip = 320 columns × ~2.8 PWV5 entries at the 6 s window + the bar
fills; overview = 320 precomputed columns (computed once at load: 0.23 ms on the host for the
62,671-entry "[track A's file name]"). Detail + overview together: ~50 µs/frame on the host, estimated
2–3 ms/frame on the ARM926 ⇒ ~5–9 % of the core at 30 fps, nothing at load. Zoom levels
`MDJ_ZOOM_MS[] = {8000, 6000, 4000, 2000}`, default 6 s; 2.13 s is the floor for 150/s data
(one entry per column), which is where a CDJ's zoom stops being useful anyway.
(`zoom6_compare.png`/`deck_screen_6s.png` were 320x240-era renders, superseded by `zoom_compare.png` at 480x272 — Addendum 19.)

---

# Addendum 18 — all three tracks rendered; two real bugs in the pdb reader fixed

Rendering the deck screen for every track we have ANLZ data for (`player/decks_all.png`:
"[track A's title]" / [track A's artist] 122.00 Fm, "[track C's title]" 110.12 10d,
"[track B's title]" / [track B's artist] 129.01 4A) needed the track row for each
ANLZ file, found via the ANLZ **PPTH** tag (UTF-16BE audio path) matched against the pdb's
file path. That lookup failed, which exposed two bugs in both pdb readers (`mdj_library.h`,
`native/pdb_read.py`) — the library is **[the library's size] tracks, not 178**:

1. **Row index read backwards.** crate-digger `row_group`: group g *ends* at `page_end − g·0x24`;
   presence flags at `end − 4`; row r's heap offset at `end − (6 + 2r)` — the offsets run
   backwards from the end. We read them forwards from the group start, which only works for
   full 16-row groups; in the partially filled last group of every page the flag bits paired
   with the wrong slots and the garbage rows were silently dropped by the sanity checks.
2. **Long strings.** `device_sql_string`: kind byte, then **u16 LE total length @+1**, pad,
   text @+4 (length − 4 bytes); **0x90 is UTF-16LE**, not BE. We read length @+2 / text @+6 /
   big-endian, so every title or artist with a non-ASCII character ('[a title]',
   '[a title or an artist]', '[a title or an artist]', '[a title]') came out empty. Short strings (odd kind byte, up to
   126 chars) were always fine, which is why the path of "[track A's file name]" still matched.
   Also fixed in the C reader: `key_id` is @0x20 and `album_id` @0x40 (we had 0x30 = bitrate
   and 0x28 = label_id); the key table cap (64) was clipping the real export's keys. Surrogate pairs are
   decoded to UTF-8 too.

Keys in Sander's library are whatever the tags say — classical ("Fm"), Camelot ("4A") and
Open Key ("10d") side by side — so the key display is a string, not an enum.

**Fonts**: `mkfonts.py` regenerates `mdj_fonts.h` from the Spleen BDFs with Latin-1 Supplement
(191 glyphs/font, 0 missing in Spleen); `mdj_fb_print` now decodes UTF-8, folds curly quotes /
dashes / ellipsis to ASCII look-alikes, and `mdj_fb_textw` counts code points. Verified on the
browser: `player/browse_accents.png` ("[a title]"). `ui_test` now takes output paths
and a `FIND=` env to scroll the browser; `browse_screen.png` shows [the library's size] tracks.
Durations cross-check: pdb duration vs PWV5 length agree within 1 s on all three tracks.

---

# Addendum 19 — corrections from the boot stream: 480x272 display, 64 MB RAM, 360 MHz

Re-reading the SB boot stream stage by stage (each CALL loads a fresh OCRAM image over the
previous one, so the merged `ram_image.bin` only showed the last stage) gives three facts that
change earlier assumptions:

- **Display is 480x272, not 320x240.** `lcd_panel=lms350` on the cmdline is ignored: the only
  panel entry compiled into the kernel is **"lms430"** (the i.MX23 EVK's 4.3" panel; entry at
  kernel offset 0xacfd1c: name "lms430", x_res **272**, y_res **480**, 16 bpp, cycle 200 ns,
  DOTCLK). That swapped x/y is the EVK BSP's quirk; the LCDIF scans **480 px per line**:
  `cdmp_next` addresses the buffer with a **960-byte stride** (110 `sub …,#0x3c0` row steps,
  `lsl #9 - lsl #5` = ×480 index math), clears/copies **0x3FC00 = 480·272·2** bytes, and the
  boot stream itself pre-fills exactly 0x3FC00 zero bytes at 0x50D00000 (the LCD bootlet's
  logo buffer; with 64 MB the EMI aliases it to 0x40D00000). So the panel is a landscape
  4.3" 480x272 RGB565 — the same across the MDJ line (one firmware). `mdj_fb.h` now treats a
  kernel report of 272x480 (or a 0x3FC00 buffer) as 480x272/stride 960, with `MDJ_FB_GEOM`
  to override at bring-up; first thing to confirm on the unit with a test pattern.
  All screens re-laid out for 480x272: `decks_all.png`, `deck_screen.png`, `browse_screen.png`.
  Zoom floor for 150/s data is now 480/150 = 3.2 s; levels 8/6/4/3.2 s.
- **RAM is 64 MB.** Stage 1 (boot_prep, "CDMP Next Bootlets 6", built on the "EVK board"
  config) runs `init_ddr_mt46v32m16_133Mhz`: DRAM_CTL10 = 0x07000200 (addr_pins 0 → 13 row
  bits), CTL11 = 0x00070202 (column_size 2 → 10 column bits), 4 banks, x16, one chip select
  = 2^13·2^10·4·2 = **64 MB** (Micron MT46V32M16, DDR at 133 MHz). This is also exactly how
  linux_prep (stage 3, OCRAM 0x2000) computes the ATAG_MEM size at runtime: it reads
  CTL10/11/14 and does popcount(cs)·4 << (13−addr_pins) << (12−column_size) << 1.
  Consequence for the player: a full S16 decode does not fit (10.6 MB/min), so playback
  decodes into a window around the playhead; the rekordbox waveform (125 KB for a 7-min
  track) and the 2.4 MB framebuffer pair are nothing.
- **CPU clock: the bootlets set 360 MHz** ("start change cpu freq (360 MHz)"), not the
  454 MHz used in earlier estimates; whether the kernel's cpufreq raises it later is to be
  read from `/sys` on the unit. Scale the CPU budgets in Addenda 13–17 by 0.8 — still fine.
- **Boot stages**: 0 = power_prep (no strings), 1 = boot_prep (clocks + DDR, 360 MHz),
  2 = **Gemini's "LCD Bootlet"** ("Resetting LCD by GPIO…", draws an XBM logo, logs
  `UnitType` and `ShiftState` — it reads the SHIFT key before Linux starts; what it does with
  it is worth a look for a pre-Linux recovery hook), 3 = linux_prep (ATAGs, jumps to the
  kernel at 0x40008000). The DRAM init table is byte-identical to Freescale's EVK bootlets.

---

# Addendum 20 — hot cues, memory cues and loops from the export (`player/mdj_cues.h`)

Layout pinned on Sander's files (hex-dumped, then parsed): rekordbox writes two generations
side by side — **PCOB/PCPT** (old: hot_cue u32 @0x0c, type u8 @0x1c, time ms @0x20, loop end
@0x24; count u16 @0x12 of the tag) and **PCO2/PCP2** in the .EXT (NXS2: hot_cue @0x0c, type
@0x10, time @0x14, loop end @0x18, loop length as numerator/denominator u16 @0x24/0x26,
len_comment u32 @0x28, UTF-16BE comment @0x2c, then **color_code, R, G, B**; count u16 @0x10).
Real contents: "[track A's file name]" hot A = 16-beat loop 19882–27751 ms and B = 16-beat loop
15948–23817 ms, both `ff8c00` orange; [track C's title] hot A = cue at 29754 ms `1aff00` (rekordbox's
default hot-cue green, written explicitly); [track B's artist] A = 8-beat loop, B = 16-beat loop. The
loop lengths check out against the grids (16 × 491.8 ms at 122 BPM = 7869 ms). No memory
cues in these three; no comments. Times are ms, converted to frames at load.

Player side: `mdj_cues_load` reads both tags (PCO2 replaces its PCOB twin), `mdj_cue_rgb`
supplies CDJ defaults when a file carries no colour (hot cue green, memory cue red, loop
orange). The deck gained **hot loops** (`hot_out[]`: pressing a hot loop seeks and arms the
loop, like a CDJ), per-cue colours, a sorted **memory cue list** and `mdj_mem_call(±1)` =
CUE/LOOP CALL. Deck suite now 30/30 checks (8 new on the real .EXT). UI: lettered colour
boxes on the detail waveform, triangles on the overview, loop regions as bars along the
bottom with in/out lines, and the A–H bank filled in the cue colours with a loop glyph
(`decks_all.png`, `deck_screen.png`).

---

# Addendum 21 — playlists, album fix, the MP3 alignment question, and the safety supervisor

- **Playlists** (`mdj_library.h`): table 7 `playlist_tree` rows = parent @0, sort_order @8, id
  @0xc, is_folder @0x10, name @0x14; table 8 `playlist_entries` = entry_index @0, track_id @4,
  playlist_id @8 (both pinned on the real file). Sander's export: its playlists and their entries
  (each playlist with its entry count, read by this reader: Addendum 57 found entries it missed; the names and
  the counts are left out of this copy). Browser gained
  playlist list / playlist contents modes in rekordbox order (`browse_playlists.png`,
  `browse_playlist.png`), plus a key column.
- **Album rows**: id is @0xc (artist_id @8), not @4 — albums never resolved before. Check:
  the tracks' album names equal the album folder in their file path (where not, they differ only
  by filesystem-safe renames); "[track A's file name]" is tagged "[an album]" in his library. Artist rows
  with subtype 0x64 use the far (u16) name offset — handled.
- **MP3 time axis** (`native/mp3_align.c`, host tool, dr_mp3 low-level decode): rekordbox's
  ms values are relative to *its* decoder's output. Known from the dj-data-converter "26 ms
  problem" (issue #3): rekordbox skips the Xing/Info/LAME control frame (1152 samples =
  26.12 ms) whenever present, even with a bad LAME CRC (cases B/C/D); Traktor decodes it as
  silence; what rekordbox does with the LAME encoder delay (576) and the decoder delay (529)
  is undocumented, and a CDJ must agree with rekordbox. The tool measures the offset between
  raw decode and rekordbox's axis two independent ways: (a) correlation of our 1 ms-hop peak
  loudness against the PWV5 heights (r≈0.998, 0.1 ms steps), (b) median attack offset over
  all PQTZ beats. Validated on synthetic files: case A (no tag) → 0.0 ms; a hand-built case D
  file (Info + LAME tag, valid CRC, enc_delay 576) with a gapless reference → **51.2 ms** =
  26.12 + 25.06 exactly as predicted, beats agreeing within 1.2 ms. **Needs one of Sander's
  MP3s + its ANLZ pair to read off rekordbox's convention** (ideally all three: [track C's title] is
  probably an LAVC file = case B, the [track B's artist] rip likely LAME = case D).
- **Safety supervisor** (`player/mdj_checker.sh`): drop-in for the stock
  `cdmp_next_checker.sh` (inittab runs that plus the long-eject `cdmp_supervisor`, and
  `kernel.panic=1` auto-reboots on a panic). It runs our player and falls back to stock
  cdmp_next — hence to the SHIFT+USB updater — when `MDJ_STOCK` sits on the stick, when
  `/mnt/settings/mdj_stock` is set, when the player exits 42, or after 3 early crashes.
  Simulated on the host (crash ×3 → stock). The stick is mounted by the app at `/tmp/0`.

---

# Addendum 22 — independent review + full verification pass (`verify.sh`)

A second agent that had not seen the code reviewed every player header for memory safety,
ARM926 pitfalls, fixed-point errors, CDJ-semantics bugs and concurrency, reproducing each
finding with its own harness. Ten findings, all confirmed by reading the code and all fixed,
each with a regression check in `deck_test.c` (suite now **41/41**):

1. **Keylock dropped most of every WSOLA hop** when the render block (512 frames in
   hello_deck) was smaller than the hop (1323): 1 s of output consumed 2.6 s of source with a
   discontinuity every 11.6 ms. Fix: per-deck leftover buffer (`kl_left`). Test [10].
2. **Quantize before the first grid anchor underflowed** (rekordbox grids start at the first
   detected beat, not at 0): CUE at track start parked the deck 4 billion frames out and it
   died. Fix: `mdj_grid_prev_beat/next_beat` extrapolate backwards at the first anchor's
   tempo; snap clamps to ≥ 1. Test [11].
3. **`long` is 32-bit on arm-linux-musleabi**: the ANLZ walkers compared `long off` with
   `uint32` lengths, so a corrupt length ≥ 0x80000000 walked 2 GB before the buffer (SEGV
   reproduced on a 32-bit build). Fix: all parsers now use `uint32_t` with subtract-form
   bounds (`tlt>N-off`), shared via the new `mdj_anlz.h`.
4. **PWV5/PWV3 entry counts were trusted** (heap over-read / malloc wrap). Clamped to the tag.
5. **pdb loader**: unchecked header/table count, partial last page, row fields past EOF,
   page-offset overflow on 32-bit. All bounded; rows need 24 B present.
6. **Slip shadow clock only synced on slip-on**: back-cue/hot cue/CALL/nudge desynced it
   (loop exit landed at beat 28 instead of 11). Fix: when not diverged the shadow follows
   the real clock. Test [12].
7. **Hot cue / back-cue during an active loop was undone by the loop wrap** on the next
   block. Fix: relocations exit the loop (points kept for reloop). Test [13].
8. **Stretcher FIFO never flushed on seeks**: ~40 ms of pre-jump audio after a hot cue with
   master tempo on. Fix: `mdj_wsola_reset` from `mdj_deck_seek` and on touch transitions.
   Test [15]. (Residual: during keylock `mdj_pos` leads the audible position by the
   stretcher lookahead, ~40 ms — a display-offset item for the UI.)
9. **Nudge/platter decay never reached zero** (±15 LSB ⇒ 14 ms/min drift). Test [14].
10. **Jog velocity int cast wrapped for tiny dt_us** (deck froze under the hand). Clamped ±64x.
Plus found by the fuzzer: a UB shift in `pl32` (`p[3]<<24` on int); and an unstable `qsort`
that made the browser order differ between libcs (tie-break on id now; 32-bit and 64-bit
renders are byte-identical).

Also added: **slip hot cue** (momentary while held, release returns to the shadow —
`mdj_hot_release`), slip scratch release lands on the shadow, slip ignored while paused;
`keylock_test` now asserts duration (0.6 % error), pitch (439.9 Hz) and identity SNR 39 dB.

**`verify.sh`** (2 minutes, 40 checks, 0 failures at this commit): SB v2 repack byte-identity
and the instrumentation image hash (`b46bb5c9…`, rebuilt from the stock image + rc.local);
converters build on host + ARM and convert the real track to valid XML; Python and C pdb
readers agree ([the library's size]); deck (41), keylock, analyser self-test, UI renders, hello_deck build;
**parser fuzzing** of the real .EXT/.DAT/export.pdb (truncation, byte flips, absurd
lengths, garbage blocks) under ASan+UBSan and again as a **32-bit x86 musl binary** (ILP32
like the target) — 4500+ mutations clean; the test suites also run as 32-bit binaries; every
ARMv5 cross-build; `arm_audit.c` proves the render/draw/parse headers need only integer
division helpers (`__aeabi_uidiv/uldivmod/ldivmod`), no soft-float; fonts regenerate
byte-identically; the README file table is complete. All shipped `.armv5` binaries rebuilt.

---

# Addendum 23 — MP3 playback, the streaming window and the player app

- **MP3 decoder: libmad 0.15.1b** (fixed point, GPL — fine next to the GPL kernel/driver),
  vendored in `player/mp3/` with a hand-written `config.h` (no autotools): FPM_ARM on the
  box (inline `smull`), FPM_64BIT on hosts. Cross-compiles to ~69 KB with only integer
  division helpers (no soft-float). `mdj_mp3.h` wraps the low-level API: ID3v2 skip,
  Xing/Info + LAME tag parse (case A–D, enc_delay/padding), a **frame index** from one header
  scan (4 B/frame), and **sample-accurate seeks**: jump to the frame holding the target, decode
  3 warm-up frames for the bit reservoir and discard the in-frame remainder. Results: decode
  equals dr_mp3's raw decode within 1 LSB (SNR 106 dB); **40/40 random seeks bit-exact** vs the
  sequential decode, on 64-bit and 32-bit builds. Host decode speed 435x realtime (x86);
  libmad on ARM9 is documented at ~25 MHz for 44.1 k stereo ⇒ well under 10 % at 360 MHz.
  Two libmad-specific lessons: (1) its fixed-point code relies on signed wraparound —
  compile it with `-fwrapv` under UBSan; (2) **non-contiguous feeding needs
  `stream.md_len = 0` + `sync = 0` at every seek**, otherwise libmad appends fresh main data
  behind stale reservoir bytes until its buffer overflows (assert in `mad_layer_III`) or
  decodes garbage.
- The rekordbox time axis is a per-track choice (`trim`): raw (after the Xing frame) or
  gapless (enc_delay + 529 dropped). The decoder exposes both; `native/mp3_align` will
  decide which rekordbox uses once an MP3 arrives.
- **`mdj_pcm.h` — the decoded-PCM window** (64 MB rules out whole-track decode): a 60 s ring
  (10.6 MB) addressed by absolute frame (slot = frame % cap), 20 s kept behind the playhead,
  lock-free between the audio thread (reads 4 taps, reports misses, publishes the playhead
  and the loop in-point) and the decoder thread (`mdj_pcm_fill_step`: re-centre on a far
  jump decoding forward from just before the target so audio resumes after ONE MP3 frame,
  then back-fills the behind margin; keeps `ahead` decoded; drops the oldest frames beyond
  the margin but never past the active loop's in-point). Publication order copy → base → len
  with 32-bit stores and compiler barriers (atomic on ARM; the single core is in-order).
  The engine reads through weak-referenced hooks so the flat-buffer tests still link.
- **`stream_test`** (MP3 → window → deck, decoder pumped synchronously for determinism):
  playback through the window is bit-exact vs the sequential decode; a hot cue 10 s away
  underruns for exactly one block and then plays exact audio from the cue; 5 wraps of an
  8-beat loop are sample-exact with no underruns (the pin works); scratching backwards stays
  in the margin; the track stops at its end. Passes for windows of 8/3, 12/4 and 60/20 s, on
  64-bit, 32-bit and ASan/UBSan builds. It found one deck bug on the way: the loop wrap
  rendered the sample AT loop_out and dropped the sub-frame overshoot (one extra frame per
  wrap); the wrap is now `pos = in + (pos − out)`, exact at any rate.
- **`mdj_player.c` — the app**: export.pdb → browser → load (path + ANLZ from the row; the
  stick is mounted read-only with `utf8` so rekordbox's non-ASCII paths resolve), MP3 →
  window → deck → ALSA (deck mutex held only while rendering a period), decoder thread, main
  loop with input poll / UI at 25 fps / LEDs, `mdj_keymap.h` (placeholder bit table +
  `MDJ_KEYMAP.txt` overrides on the stick so bring-up needs no rebuilds), `mdj_ui.h` (the deck
  screen, shared with ui_test). Exit code 42 hands over to the stock app. **`--sim OUT.raw
  SCRIPT`** runs a scripted session on the host (PLAY, loops, hot cues, pitch, master tempo,
  scratch, slip, cue, zoom, seek, screenshots) with the decoder pumped deterministically and
  an optional self-check of every rendered block against a sequential decode
  (`MDJ_SIM_REF`). `testdata/sim_session.txt` + `sim_session.png`: 11.8 s rendered,
  self-check ok, identical audio from the 64-bit, 32-bit and sanitizer builds.
  Bug found by the self-check: the sim had started the real decoder thread AND pumped the
  decoder itself — two threads in `mdj_pcm_fill_step` corrupted the ring (symptom: L≠R
  garbage on a mono-duplicated file, build-dependent). The sim no longer starts the thread;
  on the device there is exactly one decoder thread by construction.
- Sanitizers also caught two latent UBs: left shifts of negative values in the WSOLA scorer
  and the jog velocity (`c<<8`, `delta<<32`), now multiplications.
- `verify.sh` grew to cover libmad/stream/player (host, 32-bit, ASan+UBSan, ARM builds):
  40 checks, 0 failures. `mdj_player.armv5` = 210 KB static.

---

# Addendum 24 — player firmware image, audio enable, pre-roll cache, settings, fidelity

- **`mdj_player.gci`** (`build_player_fw.py`): stock image + `/usr/bin/mdj_player` (ARMv5 static)
  + `mdj_input_test` / `mdj_output_test` + our `cdmp_next_checker.sh` + `/etc/mdj_build.txt`,
  appended as later cpio members (the kernel overwrites earlier same-path entries). Kernel,
  cdmp_next and the driver stay byte-identical; the initramfs gzip is zopfli'd to the exact
  cap: stock 7,020,750 B of 7,342,846, with the player 7,164,315 B — **178 KB headroom left**.
  Verification unpacks it all the way back (LOAD CRC, SHA-1, DEK slot, kernel bytes, members,
  modes, player hash). The image is a flash candidate the day the unit arrives.
- **`mdj_checker.sh` v2**: waits up to 8 s for the stick, honours `MDJ_STOCK`, then runs
  `MDJ/mdj_player` from the stick (copied to RAM) if present — development without reflashing
  — else the baked player, else stock; rc 42 / 3 early crashes → stock. Documented in BRINGUP §3.
- **Audio enable**: the driver's `extmute_set(arg)` writes GPIO15 = !arg, and cdmp_next calls
  the ioctl (0x4004EB00) with **1** once it runs (`0x11934: mov r0,#1; bl set_audio_fix`), so
  1 = outputs live. `mdj_audio_enable(out,1)` after ALSA open, 0 before exit. Polarity to be
  confirmed by ear on the unit (it's one line if the stock call turns out to be the mute).
- **Hot/memory-cue pre-roll cache** (`mdj_pcm.h`): 0.54 s decoded at every cue when the
  decoder is idle; a jump outside the window plays from the cache instantly while the ring
  re-centres behind it. stream_test [6]: 30 blocks gapless and exact from the cache, 0
  underruns (8 s window; the cue 10 s away). Re-registered when hot cues are stored/deleted.
- **Settings** (`mdj_settings.h`): key=value, atomic rename, 2 s debounce; zoom, time mode,
  pitch range, quantize, master tempo, vinyl, MP3 trim, beat-loop size, sort. Applied to every
  newly loaded deck; the sim proves save + reload. (Location corrected in Addendum 30: on the
  USB stick as `MDJ/mdj_settings.txt`, since `/mnt/settings` only exists under the stock app.)
- **Fidelity** (`mdj_deck.h`, deck suite now **50/50**): DIRECTION REV with **slip reverse**
  (release lands on the shadow), **beat jump** ±4 (SHIFT ±16) quantized to the grid and moving
  an active loop along, **BEAT LOOP** with sizes 1/4 … 32 beats (resizes a running loop; press
  again exits, points kept for reloop). UI: title/artist **marquee**, **phrase bar** from PSSI
  with the current phrase label, browser **sort by key** and SHIFT+BROWSE **letter search**.
- **PSSI decoded**: rekordbox 6 masks the song-structure body (`byte ^= mask19[i%19] +
  count`); "[track B's title]" = mood 1 (high): INTRO@1 CHORUS@17 UP@33 CHORUS@49 … OUTRO@269
  (`deck_screen_phrases.png`). `ui_test` now draws through the player's own `mdj_ui_deck`.
- `verify.sh`: 42 checks incl. the firmware image build and the second sim session, 0 failures.

# Addendum 25 — cue/loop write-back to the stick (MEMORY / DELETE / hot cues → rekordbox)

- **What rekordbox 6 writes**, pinned on the three real exports: `.DAT` carries
  `PCOB(type 1 = hot, PCPT entries)` then `PCOB(type 0 = memory, PCPT entries)`; `.EXT` carries
  two **empty** PCOBs followed by `PCO2(hot)` + `PCO2(memory)` with PCP2 entries (colour id,
  palette code + RGB, loop numerator/denominator, UTF-16BE comment). The run sits between
  PWV3 and PQT2 in every .EXT and after PWV2 in the .DAT; everything else is copied verbatim
  and the PMAI total length is patched. PCPT layout: hot u32 @0x0c, status @0x10, 0x00010000
  @0x14, order 0xffff/0xffff @0x18, type u8 @0x1c, `00 03 e8`, time ms @0x20, loop-end ms @0x24
  (0xffffffff for a cue). PCP2: hot @0x0c, type @0x10, `00 03 e8`, time @0x14, loop @0x18,
  colour id @0x1c, 01, num/den u16 @0x24/0x26, comment length @0x28, comment, palette code,
  R G B, 40 zero bytes.
- **`mdj_anlz_write.h`**: builds the four tags from a `mdj_cues_t` and replaces the existing
  run in place (`mdj_anlz_rewrite_cues`); `mdj_anlz_save_cues` does read → rewrite →
  `<file>.tmp` → fsync → rename. **Byte-identical** to rekordbox's own bytes on 5 of the 6 real
  files (the [track B's artist] .DAT differs only in the 16 unknown PCPT tail bytes, which rekordbox 6
  itself zeroes); the other tags never move; a second save is byte-stable.
- **Deck side** (`mdj_deck.h`): `mem_in/mem_out[]` sorted memory points, `mdj_mem_store`
  (MEMORY: the cue point, or the active loop as a memory loop; same point = update),
  `mdj_mem_delete` (DELETE: nearest point within a beat), `mdj_mem_call` (CUE/LOOP CALL
  ◀ ▶, a memory loop is called as an active loop), empty pad pressed inside a loop stores a
  **hot loop** (orange 0x24) and `cue_gen` bumps on every change. `mdj_deck_export_cues`
  merges with the list the track was loaded with, so rekordbox colours, palette codes,
  comments and loop fractions survive a round trip; new points get rekordbox's defaults
  (hot green 0x16, loop orange 0x24, memory uncoloured), loop sizes are written as beats/den
  from the grid. Positions round-trip to within 1 ms (the files hold milliseconds).
- **App side** (`mdj_player.c`): writes ~1.5 s after the last change and on unload; the stick
  is remounted rw only for the write (`mount(MS_REMOUNT)`), `sync()`, then ro again. Off with
  `cue_write=0` in the settings or an `MDJ_READONLY` file in the stick root. The player still
  never touches the raw flash devices — this is the USB stick's filesystem only.
- Tests: `cues_test.c` (idempotent rewrite of all 3 exports, deck MEMORY/DELETE/hot-loop
  round trip incl. a UTF-8 comment, truncated-input robustness), the independent
  **pyrekordbox** parser reads the rewritten files, the sim session `testdata/sim_cues.txt`
  produces exactly 2 writes (debounced + unload); all of it on 64-bit, 32-bit, ASan/UBSan and
  ARMv5 builds via `verify.sh`.

# Addendum 26 — the jog "VFD" is an HT1621 segment LCD; unit-type ioctl; artwork; windowed-sinc resampler

- **Unit types** (driver `unit_type_init`, strap register `0xF005C090 & 0x1f`, readable from user
  space as the **return value of `ioctl(/dev/keyb, 0x4004FA00)`**, which is how cdmp_next gets it):
  `0x01 MDJ_1000_VFD`, `0x05 MDJ_750_VFD`, `0x09 MDJ_1000_LED`, `0x0d MDJ_750_LED`, `0x11 MDJ_500`,
  `0x15 MDJ_250`. "MDJ_1000" is the 8-inch-platter family (the MDJ-900/1000 with the hub display);
  the **MDJ-500 (0x11) has no jog display at all** — `device2_write` returns without doing anything
  for 0x11/0x15, so nothing in the player depends on it there.
- **What `/dev/vfd` drives.** Types 1/5: `spi_send_vfd_cmd12` / `spi_send_vfd_data13` bit-bang
  12-bit `100 + C7..C0 + X` command words and 13-bit `101 + A5..A0 + D3..D0` data words — the
  **Holtek HT1621** LCD-driver protocol exactly, and `vfd_init` is the canonical HT1621 bring-up
  (clear RAM, `0x29` BIAS 1/3 4-COM, `0x01` SYS EN, `0x04` TIMER DIS, `0x03` LCD ON). So the
  "round VFD" is a 32x4-segment LCD glass in the platter hub (a reviewer saw "a ring of large red
  LEDs + a blue VINYL lettering" on an LED-variant unit; the glass variant has the same content).
  Types 9/13: `set_round_led`/`apply_round_leds` — a **36-LED ring** (ids 0..35, bytes 0..4 of a
  5-byte active-low shift-register image) plus two **VINYL LEDs** (ids 0x24/0x25 = byte 4 bits 4,5,
  preserved by `leds_round_clear`).
- **Wire frames.** 8 bytes = `{u16 is_cmd, u16 cmd, u16 addr, u16 nibble}` (cmd → HT1621 command
  `cmd>>1`; data → RAM[addr&63] = nibble&15). 4 bytes = `{u16 led, u8 b2, u8 b3}`: b3==0 → clear
  the ring and light `led` (≥36 = all off); b3!=0 → b2 ? light : clear the VINYL pair.
- **Segment map** (cdmp_next `cu.c` draw routine + its two address tables at .data 0x2dcc58 /
  0x2dcc67): ring position p (0..57) → nibble k=p/4, bit = k==14 ? 1−p%4 : k odd ? 3−p%4 : p%4;
  "group 3" (the rotating marker) uses addresses {0,3,4,7,8,11,12,15,16,19,20,23,24,27,28},
  "group 2" (the cue marker) {1,2,5,6,9,10,13,14,17,18,21,22,25,26,29}: two interleaved
  **58-segment rings**. Address 29 bit 3 = the VINYL icon (set when jog mode == 3), bit 2 = a second
  icon toggled with the jog state (touch/slip — read it off the glass); 28.2/28.3/30.x/31.x unused.
  The stock VFD thread draws a 1- or 3-dot marker whose position comes from the platter/position
  state, and a single cue dot; the LED variant gets the same positions scaled ×36/58.
- **`mdj_jog.h`** implements both variants with CDJ-2000 semantics (one revolution = 1.8 s of
  track; ring A marker 3 segments playing / 1 paused; ring B = the CUE point's angle, so the dots
  line up when the playhead is on the cue or a whole number of revolutions away; VINYL + touch
  icons) with shadowed writes (a full revolution at 25 fps = 86 nibble frames). `jog_test`
  checks the map against the stock algorithm emulated in Python, decodes the frames with an
  HT1621/LED emulator, and renders `jog_display.png`. `mdj_output_test` now prints the unit type
  and walks every ring segment, the icons and a 3-revolution demo so orientation (which segment
  is 12 o'clock, direction) is read off the unit in a minute.
- **Artwork.** export.pdb table **13** = artwork rows `{u32 id, DeviceSQL path}` →
  `/PIONEER/Artwork/000NN/aNNN.jpg`; the track row's `artwork_id` is at **0x1c** (the tracks that have artwork
  reference one; every reference resolves). rekordbox writes these itself as baseline JPEGs
  (80x80; rekordbox 6 adds a larger `aNNN_m.jpg`). `mdj_jpeg.h` is a 330-line integer baseline
  decoder (Huffman with 9-bit fast tables, Q13 separable IDCT with coefficient clamps so corrupt
  files cannot overflow, libjpeg-style triangle chroma upsampling, restart markers, multi-scan;
  progressive is rejected with −2): 63 Pillow-encoded variants decode at ≥ 40.7 dB PSNR vs
  Pillow, bit-exact on x86-64 / ILP32 / ARMv5, 1400+ fuzz mutations clean under ASan+UBSan;
  0.12 ms (80x80) / 1.3 ms (240x240) on the host. The deck header shows a 40x40 tile (title and
  artist moved right), the browser a 14x14 tile in the selected row (decoded on cursor change,
  cached by id); `art_screens.png`.
- **Resampler.** `mdj_sinc_table.h` (from `mksinc.py`): 16-tap, 64-phase Kaiser(β=7) windowed
  sinc, cutoff 0.5 fs, Q14, every phase normalised to unity DC gain; coefficients are blended
  linearly between phases (Q10 sub-phase) so the position is effectively continuous. Phase 0 is
  the exact unit impulse → **0.00% pitch stays bit-transparent** (the sim self-checks still
  hold). Measured against the analytic signal (`resample_test`): multitone 1/5/10/15 kHz at ±8%
  — Catmull-Rom 18 dB SNR, sinc **72 dB**; a 15 kHz tone at +8% — images/alias −14 dB vs
  **−73 dB**. Cost ≈ 2.1× Catmull-Rom (24 vs 8.5 ns/frame on the host; estimate 2–5% of the
  ARM926 at 44.1 kHz). Selected by `clk.interp` / settings `interp=1` (default); the window
  hands the engine 16 taps (`mdj_pcm_taps16`) and the 4-tap path remains for the ring edges and
  the cue pre-roll cache.
- **ARMv5 under qemu-arm is now part of `verify.sh`**: deck/cues/stream/jog/resample tests pass,
  the JPEG decode is bit-exact with the host, and the ARM player sim self-checks against the ARM
  libmad decode (FPM_ARM differs from the x86 build by ≤ 1 LSB, mean 0.0006 — the reference has
  to come from the same decoder). 66 checks, 0 failures. `mdj_player.armv5` = 246 KB static;
  `mdj_player.gci` has 160 KB of initramfs headroom left.

# Addendum 27 — the real files: MP3 time axis settled, .2EX 3-band format, and four bugs they exposed

Inputs: the three MP3s ([track A's title] 320k CBR no Xing; [track C's title] 128k CBR with a bare Xing frame; [track B's artist]
VBR with a LAME 3.97 tag, CRC ok, enc_delay 576/padding 2004), their `.2EX` files and the four
artwork JPEGs rekordbox wrote (a46/a179, 80x80 and the `_m` 240x240 copies).

- **rekordbox 6's MP3 time axis, measured** (cross-correlating rekordbox's own 150/s waveform
  with the raw decode of every frame; r = 0.95–0.97 at the right lag, < 0.7 one frame away, and
  the beat grid's click onsets confirm it to ±1 ms on the two percussive tracks):
  case A (no Xing/Info): t=0 at the first frame; case B (Xing, no LAME tag): the control frame
  is skipped (t=0 at the second frame, the "26 ms problem"); **case D (LAME tag with valid CRC):
  the control frame is NOT skipped** — it is decoded as 26 ms of silence and nothing is
  trimmed (enc_delay is ignored). This is exactly dj-data-converter's table (A 0, B 26, C 26,
  D 0 ms); case C (bad CRC) is taken from there (= B). The PVBR seek table agrees: its last
  entry is the sample count rekordbox uses — all frames for A and D, frames−1 for B — and for
  the VBR file its 400 entries point at frame `round(i·N/400)+6` (a constant 6-frame decoder
  lead; the player uses its own frame index, so it only served as a cross-check).
  `mdj_mp3.h` now has `MDJ_MP3_TRIM_REKORDBOX` (default; keeps the control frame for case D)
  next to GAPLESS / CTRL / RAW, and `axis_test` reproduces the lag-0 match through the player's
  own decoder on all three files (−0.1 / −0.4 / −0.3 ms).
- **ANLZ0000.2EX**: `PWV7` = 3-band detail, 3 bytes/entry = (LOW, MID, HIGH) 0..127 at 150/s
  (byte0 correlates 0.88–0.91 with the 20–200 Hz peak envelope, byte1 0.80–0.92 with 200 Hz–2 kHz,
  byte2 0.84–0.89 with 2–16 kHz, ~linear in amplitude); `PWV6` = 1200-column 3-band preview
  = the per-column MEAN of PWV7 (r up to 0.97) with its own per-band scale (highs boosted
  ~2x); `PWVC` = 3 × u16 (100/102/100, 134/97/145, 84/100/113) — probably per-band gains in
  percent, kept but not applied. `mdj_wave.h` loads both (`mdj_wave_load3`), renders the
  CDJ-3000 "3Band" look (low blue, mid amber, high white, layered) with the overview built from
  PWV7 so both views share one scale; SHIFT+ZOOM / settings `wave=1` / sim `WAVE` toggle it.
- **Artwork**: rekordbox's real JPEGs (baseline, JFIF, 80x80 and 240x240 `_m`) decode at
  50–55 dB PSNR vs Pillow — 0.12 ms / 1.7 ms on the host.
- **Bugs the real VBR file exposed (all fixed, regression-tested):**
  1. Seeks: libmad's bit reservoir reaches back 511 *bytes*, which with the 104-byte frames a
     VBR encoder writes for silence is more than the 3 warm-up frames assumed — the first music
     frame after a silent intro decoded as silence after a seek. The warm-up now walks back by
     bytes (≥ 512 B, 3–12 frames); `mp3seek_test`: 300 random seeks bit-exact on all files.
  2. Window fill order: after a far jump the whole 40 s ahead was decoded before a single frame
     behind the playhead, so a backward scratch within ~3 s of a hot cue hit silence (1791
     underrun blocks in the real session). Now: 2 s ahead, 2 s behind, the rest ahead, the rest
     behind, and back-fill decodes 8-frame chunks per seek. Real session: 1 underrun (the far
     SEEK itself), back-scratches right after jumps are covered.
  3. Loop + relocation: a seek far past an active loop's out point made the render wrap one
     loop length per block ("spiral"), each wrap re-centring the window. A position more than a
     loop length outside now leaves the loop (points kept); `mdj_deck_search` leaves it up front;
     reverse play inside a loop now wraps in→out; `mdj_reloop` jumps back to the stored loop
     (the RELOOP key just re-armed it in place). Deck suite 55/55.
  4. The sim self-check compared output with the decode at rate 1.0 even at fractional
     positions (after scratching), where the interpolator legitimately differs; it now checks
     integer positions only.
- `verify.sh`: optional `MDJ_REAL=dir` section (axis, seeks, stream, the real session on host
  and ARMv5-under-qemu, 3-band render, real artwork) — 70 checks with it, 0 failures.
- **Correction (screenshots):** the first screenshots of this round showed the wrong artwork
  next to a title — `ui_test` took a single `ART=file` for whatever track it rendered, and the
  `--track` sim path has no library row, so it showed the file name and the placeholder. Both
  now resolve the artwork the way the device does: `ui_test STICK=dir` and the sim's `LOAD id`
  (on `--stick DIR` laid out like the USB stick) go pdb row → artwork table → `/PIONEER/Artwork`
  file; `verify.sh` checks [track B's artist] → a179, [track A's title] → a46, [track C's title] → none.

# Addendum 28 — will it run on the MDJ-500? (what can be verified without the unit)

- **One firmware for the whole MDJ line.** Gemini publishes a single "MDJ Series 6.10 Update"
  (`cdmpnext_update_6.10.gci`, the file this project is built from); the driver's `unit_type_init`
  prints labels for six variants; the kernel's `mxsfb` probe and 255 call sites in `cdmp_next`
  branch on the same strap register (`0xF005C090 & 0x1f`). So the image Sander would flash on an
  MDJ-500 is the one we have, and it selects the MDJ-500 behaviour at run time — there is no
  separate MDJ-500 build to obtain.
- **Which type is the MDJ-500.** The driver's codenames are not the marketing names: the stock
  app issues `ioctl(CDROM_DRIVE_STATUS)` only for type 0x11, i.e. 0x11 ("MDJ_500") has a CD drive,
  so it is the MDJ-600, and 0x15 ("MDJ_250") is the **MDJ-500**; by the same bit (0x04 = no CD)
  0x05/0x0d ("MDJ_750" VFD/LED) are the MDJ-900 and 0x01/0x09 the MDJ-1000. The player treats
  0x11 and 0x15 identically (4 pads, no hub display), so the correction changes names, not code.
- **Display.** The kernel's framebuffer probe distinguishes only "650 units" (types 6/7, a
  different panel init) from everything else; 0x15 takes the same path as the MDJ-900: the
  480x272 LMS430-class panel, which matches Gemini's "4.3-inch full-color display" for the
  MDJ-500. `/dev/fb0` geometry is read at run time anyway (`MDJ_FB_GEOM` override exists).
- **Controls.** MDJ-500 = 4 hot cue pads (Gemini spec), 5-inch platter, no hub display, same
  43-byte input record and 14-byte LED map from the same driver. The player now carries a
  per-unit profile: `mdj_unit_pads()` (4 for 0x11/0x15, 8 otherwise) drives the pad bank and
  ignores pad presses beyond the panel; `--unit 0x15` makes the sim behave as an MDJ-500
  (`testdata/sim_mdj500.txt`: 4 pads drawn, pad F ignored, zero jog-display frames). Because
  the stock app scales the pitch fader differently on the small units (`0x1b240`: a different
  ADC span for the shorter fader), the fader is now calibrated from `MDJ_KEYMAP.txt`
  (`PITCH=min:centre:max`, read off with `mdj_input_test`), with a centre dead zone, and the
  platter encoder resolution from `JOG=ticks` — both unit-specific numbers become stick-side
  settings instead of rebuilds.
- **What only the unit can settle** (same list as for the MDJ-900, nothing MDJ-500-specific):
  button/LED bit positions, the fader's raw span, encoder ticks per revolution, ALSA device
  index, audio-enable polarity. The safety story is unchanged: flash the unmodified 6.10 stock
  file first (Gemini's own update path on that unit), then `mdj_player.gci`; the supervisor
  falls back to the stock app on crashes or `MDJ_STOCK`, and the player never opens the flash.

---

# Addendum 29 — CPU budget: what the stock app spends, what ours spends (measured)

Sander's question: a YouTuber found the stock players "smoother with the waveform off". Does ours
run lighter? The box is one ARM926EJ-S at 360 MHz, no FPU, no divide instruction, 16 KB caches,
64 MB DDR shared with the LCD DMA. Everything below is counted, not estimated: ARM instruction
counts come from qemu-arm's exec log (`player/tools/armcount.sh`, exact per translated block, per
function with a `-g` build; no cycle model, so memory stalls come on top of every number).

## The stock app (`cdmp_next`, from the binary — it cannot be run here)
- **Soft-float everywhere.** 2,300+ call sites into libgcc's software floating point through the
  PLT: 174 `__aeabi_dmul`, 123 `dadd`, 72 `dsub`, 45 `ddiv`, 142 `fmul`, 108 `fadd`, 81 `fsub`,
  105 `fdiv`, 186 `i2f`, 152 `i2d`, 101 `d2iz`, 97 `f2iz`, 96/89 `dcmplt`/`dcmpgt` ... Each is a
  function call of tens to hundreds of instructions on a core without an FPU.
- **It analyses on the box.** BPM detection runs on the unit ("Too much time for precise BPM
  calculation, releasing RUDE BPM" — a time-boxed job that is cut short, i.e. it competes with the
  deck; the function at `0xdae4` is float: `fmul`/`fdiv`/`fsub`/`fcmp` per step) and so does the
  waveform ("We haven't full waveform in vcdb" → computed and stored with `vcdb_set_waveform`;
  "Analyze tracks" in the menu). With the waveform off, none of that runs — which is the simplest
  reading of the YouTuber's observation, but it is a reading, not a measurement.
- C++ with reference-counted strings (the two most-called internal functions, ~2,000 call sites
  each, are string destructors), 1,284 `printf` + `syslog` call sites (console logging from the
  real-time paths), 101 `usleep` polling loops, 18 threads created.
- The MP3 decode itself is Freescale's fixed-point `lib_mp3_dec_arm9_elinux.so`: not the problem.

## Ours — per second of audio / per frame, ARM instructions ([track A's file name], 44.1 kHz, real export)
| what | before | now | at 360 MHz, 1 instr/cycle |
|---|---|---|---|
| MP3 decode, libmad FPM_ARM (`synth_full` 28 %, `III_imdct_l` 16 %, `dct32` 12 %) | 18.7 M/s | 18.7 M/s | 5 % |
| resampler at +8 %: 16-tap sinc / Catmull-Rom | 14.1 / 5.3 M/s | 14.1 / 5.3 M/s | 4 % / 1.5 % |
| master tempo (WSOLA, incl. the clock at 1.0) | 146 M/s | 38.9 M/s | 11 % (was 40 %) |
| deck screen frame, 3-band waveform (25 fps on the box) | 2.54 M | 0.72 M | 5 % (was 18 %) |
| deck screen frame, RGB waveform | 2.40 M | 0.56 M | 4 % (was 17 %) |
| browser screen frame | ~1.7 M | ~0.84 M | 6 % |
| memcpy/memset/memmove in a 10 s session | 253 M (8.3 %) | word-wise | — |
| 10 s playback session (play, +8 %, 4-beat loop, far seek, 2 s master tempo), total | 3.04 G | 2.56 G | 2.2 G of it is the decoder filling the 60 s window twice (load + far seek): a burst, not a rate |

Steady state while playing with the screen on: decode 19 + sinc 14 + screen 18 (3-band at 25 fps)
+ jog display/LEDs/input (< 1) ≈ **52 M instructions per second ≈ 15 % of the core at one
instruction per cycle**; master tempo on adds 39 M/s. The honest caveat: the ARM926 does not do
one instruction per cycle on this workload (multiplies are 2–3 cycles, 16 KB caches, and every
pixel store goes out through the write buffer to a DDR the LCD controller is also reading at
16 MB/s), so real shares will be higher — likely 1.5–2x. Even at 2x it is a third of the core
with everything on. What the unit will tell us is `top` and the audio thread's xrun counter.

Bursts: the decoder fills the 60 s window after a load (39 s ahead = 0.74 G instructions, 2–3 s of
CPU) and after a far seek (20 s behind + 39 s ahead = 1.1 G, 3–4 s), the 2 s around the playhead
first. The audio thread is unaffected (real-time priority, below); the screen shares the core with
a niced decoder for those seconds.

## What changed (the "now" column)
1. **No division in the waveform strips.** ARMv5 has no divide; the 64-bit helper costs ~200
   instructions, the 32-bit one ~45. The detail strip did 4 × 64-bit divisions per column
   (frame→entry mapping) plus 3 × 32-bit (`/127` bar heights) and the overview 4 per column:
   ~3,400 divisions = 0.68 M instructions per frame, 27 % of the frame. Now: an exact
   quotient/remainder accumulator steps the entry index per column (`mdj_colstep_t`, floor of the
   rational — differs from the old double-truncation in 0.07 % of columns by one entry), bar
   heights come from a 128-entry table per strip, the PWV5 colour normalisation (`r*255/m` ×3 per
   column) from a 512-entry table built once. Renders are pixel-identical before/after the
   painter change (`cmp` on ui_test's output).
2. **Each waveform pixel is written once.** A 3-band column was three overlapping fills (low,
   mid, high: up to 2×(hl+hm+hh) stores); now three vertical-line segments per side with the
   colour decided by distance from the centre line (`mdj_wave_col3h`, `mdj_fb_vline`). Same for
   the RGB core/outer bars.
3. **Word-wide fills** (`mdj_fb_fill`: two pixels per store, 8-way unrolled) and the deck screen
   clears only the 128 rows the waveform strips do not repaint.
4. **memcpy/memmove/memset.** zig 0.17's compiler_rt resolves them to its byte-loop "small"
   versions in a -Os static link (6 instructions per byte: 253 M of the session's 3.04 G
   instructions, every PCM block, every pixel row, every struct copy). `atomics.c` now carries
   word-wise versions (an object file beats an archive member); verify.sh checks `memcpySmall`
   is gone.
5. **Master tempo 3.75x cheaper.** The WSOLA splice search scored 1,059 candidates × 221
   64-bit MACs with a 64-bit division and a 64-bit isqrt each, per 30 ms hop (146 M/s — the
   single heaviest thing in the player, 40 % of the core). Now: mono 12-bit copies of the
   template and the search region made once per hop, 16×16→32-bit MACs (single-cycle on the
   ARM926), every candidate scored on every 6th sample, the best four re-scored on every sample,
   candidates compared by cross-multiplication instead of division. A coarse pass that skips
   candidates (stride 2 or 4) loses 10 dB on the two-tone test — its near-equal maxima are 1–2
   samples wide — so the pass stays complete. `keylock_test` now also measures splice artefacts
   (two-tone least-squares fit per 0.5 s block): worst case **40.9 dB** across tempos
   0.80–1.50 vs 37.1 dB for the old exhaustive search. Identity at 1.0: 39.5 dB.
6. **Thread priorities.** The audio thread runs `SCHED_FIFO` 50 (nothing the screen or decoder
   does can delay an ALSA period), the decoder thread is niced +10 (its post-seek bursts yield to
   input/UI), the main loop (input at 500 Hz, screen at 25 fps, LEDs, jog display) stays normal.
   Silent no-ops in the sim and when not root.

## Artwork and the other one-offs (Sander: "even with the artwork loading?")
Measured the same way, per decode (`cpu_bench art`): the 80x80 rekordbox artwork file → 40x40
deck tile **2.6 M** instructions (~7 ms), → 14x14 browser tile **1.7 M** (~5 ms); the 240x240
`_m` copy → 40x40 was 11–18 M (30–50 ms). The deck tile now uses the 80x80 file (the `_m` copy
only when the small one is missing) — at 40x40 the two are indistinguishable (`art_compare.png`
in the session notes; the Pillow comparison in verify.sh still holds). So: a track load costs the
ANLZ parse + overview + cues + grid + phrases + art ≈ 40 M instructions ≈ 110 ms, once, in the
main thread (the decoder thread starts filling the window in parallel and the audio thread is
real-time); browsing decodes at most one 14x14 tile per frame (≤ 25 × 1.7 M = 43 M/s = 12 % of the
core only while the encoder is being spun as fast as it goes, 0 when it rests). The library load
on stick insertion (export.pdb parse + sort of [the library's size] tracks) is ~30 M ≈ 80 ms plus the USB read.
None of these is on a per-period or per-frame path; the per-frame and per-second table above is
the whole steady-state cost.

## What is structurally lighter than stock, independent of the numbers
- Nothing is analysed on the box: the waveform columns, beat grid, BPM, key, cues and phrases
  come from the rekordbox export, so loading a track costs a file read + a 480-column overview
  (0.23 ms on the host) and the screen reads precomputed entries. There is no background job
  competing with playback other than the decoder's own window fill.
- Integer only. verify.sh's soft-float audit shows no `__aeabi_[df]*` helper in any render,
  draw or parse path; libmad is fixed point (FPM_ARM), the resampler is Q14, WSOLA is 16-bit.
- No logging in the real-time paths, no string objects, no XML at play time.

Tools: `player/cpu_bench.c` (decode / resample / keylock / ui frames), `player/tools/armcount.sh`
(qemu exec log → `tools/tbcount.c` → total + per-function + per-call-site counts),
`player/testdata/sim_cpu.txt` (the 10 s session). verify.sh §5b re-measures a deck frame (≤ 1.0 M),
master tempo (≤ 60 M/s) and decode (≤ 30 M/s) on every run and fails if they regress.

---

# Addendum 30 — would anything flashed this session have bricked the unit? (audit) + two things the box would have shown

Sander's question after the CPU work. Short answer: no — nothing in this session touches the
boot chain — but auditing it against the stock rootfs turned up two things that would have
*misbehaved* on the unit without bricking it, both now fixed and tested.

## What a flash of `mdj_player.gci` actually changes
The image is the stock 6.10 SB stream with three members appended to the initramfs cpio
(`/usr/bin/mdj_player`, our `/usr/bin/cdmp_next_checker.sh`, `/etc/mdj_build.txt`) plus the two
bring-up tools; the kernel region is byte-identical to stock (the builder verifies it), the SB
header/CRCs are recomputed by the same code that round-trips the stock file byte-for-byte
(`sbv2_pack --selftest`), and the stock app, the stock updater (SHIFT+USB), the bootlets and the
NAND layout are untouched. The player never opens a flash device (no `/dev/mtd*`, `/dev/ubi*`:
`grep` over the player sources finds none), so the worst a player bug can do is crash, and the
checker then runs the stock app. A brick would need the SB stream itself to be unbootable, and
that path is exercised by flashing the unmodified stock 6.10 first (same file, same updater).
Power loss during the NAND write is the one risk every firmware update shares.

This session's changes, one by one: waveform/UI arithmetic and painters (pixel-identical renders,
clipping unchanged, fuzz + ASan + 32-bit + ARM runs green); word-wise memcpy/memset/memmove
(exercised by every ARM test under qemu, including the bit-exact decode self-check); the WSOLA
search (audio-only, test-covered); the audio thread at `SCHED_FIFO` (the one change with a
system-wide failure mode: a real-time thread that spins starves everything — it blocks in the
ALSA write every period, the kernel's RT throttle (`sched_rt_runtime_us`, present since 2.6.25)
caps it at 95 % regardless, and the pump's non-blocking return paths now sleep after two idle
rounds); the niced decoder; artwork from the 80x80 file. None touches boot.

## Found by auditing against the stock rootfs
1. **The stock BusyBox has 63 applets.** `ash cat chroot cp date dd df dmesg echo egrep env fdisk
   fgrep free getty grep halt ifconfig init insmod ip kill killall klogd ln ls lsmod md5sum
   mkdir mkfifo mknod modprobe mount mv nice pidof ping poweroff ps pwd reboot renice rm rmdir
   rmmod route rx sh sleep stty sync sysctl syslogd time top tty udhcpc umount uptime vi which
   zcip` — no `cut`, no `chmod`, no `usleep`, no `head/tail/wc`, and `sleep` may not take
   fractions. Our checker used `cut` (uptime for the early-crash counter: it would have read as
   0 and turned "3 crashes within 30 s" into "3 crashes ever"), `chmod` (the MDJ/mdj_player
   development override would never have been taken: the `&&` chain broke, silently) and
   `sleep 0.5` (the 8 s wait for the stick to enumerate could have been 0 s, so MDJ_STOCK on
   the stick might not have been seen at boot). Not a brick — the baked player still ran and
   crashes still fell back to stock — but two of the three escape hatches were weaker than
   documented. Fixed: uptime via `read` (builtin), no chmod (vfat mounts give 0755; the copy is
   checked with `-x`), `sleep 1` x 8. `checker_test.sh` now runs the script under a POSIX shell
   whose PATH holds exactly those 63 names and walks the five scenarios (respawn, rc 42, three
   early crashes, MDJ_STOCK, stick override), and statically checks every command word of the
   script against the applet list + ash builtins. verify.sh runs it.
2. **`/mnt/settings` is the stock app's, not init's.** The 2 MiB UBIFS volume on mtd1 is
   attached and mounted by `cdmp_next` at run time (`ubiattach /dev/ubi_ctrl -m 1`,
   `mount -t ubifs ubi0:settings /mnt/settings`, with a `flash_eraseall /dev/mtd1` recovery path
   we must never imitate). While our player runs the directory does not exist, so settings
   would never have persisted. They now live on the USB stick as `MDJ/mdj_settings.txt`
   (written through the same read-only→rw remount as the cue write-back, `MDJ_READONLY`
   blocks it, `--settings FILE` overrides for the sim) — which is also how a CDJ keeps MY
   SETTINGS on the USB device. The checker's `/mnt/settings/mdj_stock` flag stays as a
   stock-side opt-out and is documented as such. Found while testing this: `mp3_trim` was never
   read back (the key parser stopped at the digit) — fixed, and the check counts all 12 keys.

## Also confirmed in the stock init
`kernel.panic=1` (a kernel panic reboots instead of hanging), the root is the initramfs
remounted read-write (so `/tmp` is RAM and writable; `/mnt/rwfs` is a separate 512 KB tmpfs),
`modules` only loads `ehci-hcd`, and `cdmp_supervisor` (the long-eject watcher) is still started
by inittab before the checker — it kills by the name `cdmp_next`, which never matches ours.

---

# Addendum 31 — rekordbox My Settings from the stick (and AUTO CUE)

Sander: "is there a way we can also use rekordbox settings?" Yes: rekordbox exports the player
settings a DJ keeps in Preferences > My Settings to the USB device as `PIONEER/MYSETTING.DAT`,
`MYSETTING2.DAT` and `DEVSETTING.DAT` (plus `DJMMYSETTING.DAT` for the mixer), the same files a
CDJ reads with [MY SETTINGS] > [LOAD]. The format is documented by rekordcrate and pyrekordbox
and was checked here against rekordcrate's reference export (`player/testdata/mysetting/`):
`u32 0x60 | brand[32] | software[32] | version[32] | u32 len | body | u16 CRC-16/XMODEM(body) |
u16 0`, brand "PIONEER" (40-byte bodies) or "PIONEER DJ" (DEVSETTING, 32 bytes), 0x80-based
enums. `mdj_mysetting.h` parses the three (a bad CRC rejects the file) and writes them back
byte-identically from the parsed struct (`mysetting_test` proves both on the reference files).

## What is honoured (My Settings → ours → the deck)
| rekordbox setting | ours | effect |
|---|---|---|
| QUANTIZE on/off + QUANTIZE BEAT VALUE (1, 1/2, 1/4, 1/8) | `quantize`, `quantize_beat` | cue/loop points snap to the beat or its subdivision (`mdj_snap`) |
| AUTO CUE on/off + AUTO CUE LEVEL (−36…−78 dB, MEMORY) | `auto_cue`, `auto_cue_level` | on load the deck cues and parks at the first sound above the level (PCM scan while the window fills, ≤ 20 s), or at the first memory cue (MEMORY; none → −78 dB) — like a CDJ, PLAY starts the music |
| TIME MODE elapsed/remain | `elapsed` | time display |
| JOG MODE CDJ/vinyl | `vinyl` | platter behaviour |
| MASTER TEMPO | `master_tempo` | keylock |
| TEMPO RANGE ±6/±10/±16/WIDE | `range_i` | fader range |
| HOT CUE COLOR on/off | `hotcue_color` | pads and markers in rekordbox's colours, or green (loops amber) |
| BEAT JUMP BEAT VALUE 1/2…64 | `beatjump` | BEAT JUMP keys (1/2 beat → 1; SHIFT = 4×) |
| WAVEFORM COLOR blue/RGB/3Band | `wave_mode` 2/0/1 | the blue mode draws rekordbox's PWV3 (height + whiteness from the .DAT) |
| WAVEFORM CURRENT POSITION centre/left | `wave_pos` | playhead at 1/2 or 1/4 of the detail strip |
| WAVEFORM DIVISIONS phrase/time scale | `wave_phrase` | phrase bar or minute ticks under the detail view |
| OVERVIEW WAVEFORM TYPE half/full | `overview_half` | overview mirrored or bottom-anchored |
| KEY DISPLAY FORMAT classic/alphanumeric | `key_alnum` | "Fm" ↔ "4A" (`mdj_keyname.h`, both spellings and both forms accepted from the pdb) |
| PLAY MODE, HOT CUE AUTO LOAD | stored only | continue/single and hiding rekordbox hot cues are not implemented (hiding would risk the cue write-back dropping them) |
| LCD/jog/pad brightness, jog ring, slip flashing, on-air, language, needle lock, eject lock, sync, phase meter, jog display mode, vinyl speed adjust | ignored | no such hardware/feature here; kept in the struct so a save writes them back unchanged |

## Policy
At stick mount, after `MDJ/mdj_settings.txt`: if `PIONEER/MYSETTING.DAT` is newer than our file
(or ours is absent) and `rb_settings=1` (default), the rekordbox settings are applied and our file
is rewritten (so it is newer until rekordbox exports again). SHIFT+MENU (sim: `MYSETTINGS`)
loads them on demand — the CDJ's [LOAD] — with "MY SETTINGS LOADED" on the status line;
`MYSETTINGS_SAVE` (sim; no key yet) writes our settings back into rekordbox's three files, so a
stick saved here loads on a real CDJ. The sim scenario (`testdata/sim_mysettings.txt`, verify.sh
3b) shows the round trip: load at mount → the toast → a save that reproduces the reference
MYSETTING/MYSETTING2 byte for byte (DEVSETTING differs only in the version string).

## AUTO CUE is new
It was missing: a loaded track sat at frame 0. Default now ON at −78 dB (the CDJ factory
setting), thresholds 32768·10^(dB/20) = 519…4 LSB on either channel. [track A's title] parks at 0.208 s,
[track B's artist] at 0.204 s (both have a fifth of a second of digital silence); at −36 dB 0.210/0.213 s.
The scan pumps the decoder synchronously from frame 0, so it costs nothing extra: the window
needed those frames anyway, and the cue point joins the pre-roll cache for an instant start.

Gallery (`player/screens/`): 21 screenshots from the sim on the stick layout — `testdata/sim_gallery.txt`
(default settings: browser, SORT, playlists, load/auto cue, RGB/3-band, loop, master tempo, slip
+ scratch, zoom 8 s / 3.2 s, hot cue, a second track), `sim_gallery_myset.txt` (the reference My
Settings: blue, HALF, REMAIN, colours off, the toast), a `--settings` run (LEFT playhead, time
scale, alphanumeric key, colours on) and `sim_mdj500_lib.txt` (`--unit 0x15`). New sim events for
it: `SCREEN browse|deck`, `ROTARY n [letter]`, `SORT`, `PLAYLISTS`, `OPEN`, `ZOOMSET i`,
`PITCHRANGE i`. One fix it exposed: with HOT CUE COLOR off the loops were green instead of orange
(the UI ignores the stored colour when `hot_has_rgb` is 0) — now green cues / orange loops.

---

# Addendum 32 — the pitch fader, decoded from the GPL driver (why stock feels imprecise, what we inherit)

Sander asked whether the complaints about the stock pitch fader apply to us. The fader value the
player receives is made in the kernel driver (`modexample.ko`, unstripped), so the chain can be
read exactly:

1. The i.MX23 LRADC samples the fader at 12 bits through the ADC mux (`lradc_irq_handler` →
   `pitch_set_value`).
2. `pitch_set_value` averages 8 samples, then `trig_value` applies a hysteresis of 4 counts with
   a confirmation counter (a change must persist before it is accepted).
3. `pitch_pot_read` → `normalize_range(value, 1, pitch_midValue, 35, 3585)`: the raw span
   35..3585 is mapped to **−400..0..+400** around `pitch_midValue`, with a **±90-count dead band**
   in which the result is exactly 0; outside it the first step is ±1. 90 counts of a 3550-count
   span on a 100 mm fader ≈ 2.5 mm each side: about 5 mm around the detent in which nothing
   happens, followed by a step.
4. `pitch_midValue` is the compiled-in constant 1800 (`.data`). `pitch_set_mid_value`, the
   routine that would measure the detent, has **no caller**: the centre is never calibrated. On a
   unit whose detent does not sit at exactly 1800 counts, the dead band is off-centre — one side
   of the detent responds sooner than the other, and 0.00 % may not be at the detent at all.
5. `device1_read` puts that value at offset 12 of the 43-byte record, so **the record carries
   −400..+400, not the raw ADC**. The keymap default is now `PITCH=-400:0:400` (it assumed
   0..4095). `mdj_input_test` on the unit still confirms the three numbers.

Resolution is not the problem: 400 steps per side give 0.015 % at ±6 %, 0.025 % at ±10 %,
0.04 % at ±16 % and 0.25 % at WIDE — at or better than a CDJ-2000NXS2 (0.02 / 0.05 / 0.05 /
0.5 %). The dead band and the fixed centre are. The stock app adds its own scaling on top
(`0x1b240`, different for the small units), which we cannot run here.

What our player does with it: the per-unit calibration (`PITCH=min:centre:max` read off the
unit, so the detent IS 0.00 %), its own small centre band (0.5 % of the range, i.e. ±0.05 % at
±10 %), a Q16 pitch and a 32.32 clock, so nothing is lost after the driver. What it cannot do is
see inside the driver's ±90-count band. Removing that needs the driver: `normalize_range` holds
the constant as seven instruction immediates (`#0x5a`); a byte patch to e.g. `#0x0a` (±10
counts ≈ 0.3 mm) in a copy of the module that the checker loads only when our player runs (the
stock path keeps the stock module; if the swap fails the stock module stays and the player
runs with the band) would give the full resolution to the detent. Not done — it is a
bring-up item once the unit shows the real numbers (ADC margins, detent position).

LINK, for the record: the stock LINK is **NFS over Ethernet** — `/nfs_init.sh`, `mount.nfs`, a
`nfsd` that gets `renice +5`, "Cannot execute NFS action on side - MUSIC is ON", link-local
addressing (`zcip`/`udhcpc` applets) — one unit exporting its stick to the other. Our player has
no LINK at all; it is not a fixed problem, it is an absent feature (the kernel keeps eth0, the NFS
client/server and `nbd.ko`, so a simpler read-only share mounted as a second stick is possible
later, and would need two units with LINK ports — the MDJ-500's listing shows only USB).

---

# Addendum 33 — the long diagnostic run (soak): an hour of random DJing through the sim, what it found

`player/soak.py` writes a reproducible session (seed) of the events a DJ produces — play/pause,
cue, hot cues, loops of every size, slip, quantize, master tempo, pitch changes, nudges and
scratches at realistic platter speeds (1–12 ticks per 2 ms poll), memory cues (with the cue
write-back on ANLZ copies), reverse, beat jumps, zoom/waveform/time toggles, far needle jumps,
and in library mode LOADs among the three real tracks, browser traffic, SORT, playlists and
rekordbox My Settings loads — and `player/soak_run.py` runs and judges it. The judge: the
session must run to END; every block rendered at 1.0 outside loops and jog activity must equal
the sequential decode sample for sample (`MDJ_SIM_REF`); window underruns may only occur at far
needle jumps (one period of silence at most per SEEK — the decoder has no data there yet — and
nowhere else); 0 cue-write errors and the rewritten ANLZ copies must still parse; the same
session twice must render byte-identical audio; ASan/UBSan/LeakSanitizer clean; the ARM build
under qemu-arm must pass the same self-check against the ARM decode; peak RSS of the 60-minute
run must not exceed the 10-minute run's.

## Results (60-minute sessions, [track A's title] / the stick layout)
| leg | events | far jumps | underruns | verdict |
|---|---|---|---|---|
| track, 60 min, self-check | 41,776 (67 SEEKs, 150 hot cues, 23 cue write-backs) | 67 | 30 | all at SEEKs; audio bit-exact |
| library, 60 min (37 LOADs, 14 My Settings loads, browser) | 36,415 | 97 | 2 | — |
| determinism, 10 min ×2 | | | | byte-identical |
| ASan + UBSan + LeakSanitizer, 10 min | 5,055 | 11 | 7 | clean |
| ARMv5 under qemu-arm, 10 min, ARM self-check | 5,481 | 9 | 2 | bit-exact vs the ARM decode |
| memory | | | | 84 MB at 10 min, 85 MB at 60 min — both carry the self-check's 70 MiB reference decode, which is test scaffolding; the player alone peaks at 14 MB (track) / 15 MB (library) in the 32-bit build, see Addendum 34 |

Rendered 60 minutes of audio in ~50 s on the host; the whole run is about six minutes.

## What the first 5 minutes found (32 underruns → 1)
Harness artefacts first: the self-check flagged a block during a nudge (the jog changes the rate
inside the render, after the "plain block" test) — the test now also requires an idle jog; the
first periods after PLAY at t=0 underran because the sim rendered before its first fill — it now
gives the decoder the ~2.6 s head start its thread has on the device; scratch events of 300
ticks per 2 ms meant 64× platter speed — unrealistic, and the jog clamp is now ±16× (a hard
backspin is 5–9×; 20 s behind the playhead stays decoded). Then three engine gaps, all fixed:
1. **A paused deck did not pull the window to itself.** CUE back-jump to a point outside the
   window, pause, PLAY: the first period after PLAY was silence, because only a *render* miss
   asked the decoder to re-centre. `mdj_pcm_hint` now requests the re-centre whenever the
   playhead is outside the window, playing or not.
2. **The CUE point had no pre-roll.** Hot and memory cues were cached, the main cue was not, so
   a back-cue to a far cue point started late. The cache list now begins with the CUE point and
   is rebuilt when it moves (a cue set while paused).
3. **Leaving slip far from the shadow underran.** With slip on, a hot cue or loop can take the
   playhead a minute away from the shadow that keeps running; on release the shadow's region
   was long gone from the window. The last cache slot is now a rolling pre-roll at the shadow,
   refreshed by the decoder whenever the shadow moves past it (~21 MP3 frames every 0.3 s
   while slipping far away), and the window floor keeps the shadow when it is near.
Also hardened: a cache rebuild now re-checks the cue generation before marking its buffer
valid (a MEM press during the rebuild could have published stale audio under a new cue point);
the sim's framebuffer is freed (the one LeakSanitizer report, sim-only).

What remains by design: one period (11.6 ms) of silence after a needle jump into a region the
decoder has not reached — on the device less, since the decoder thread needs ~1.5 ms for the
first MP3 frame while the audio thread's next period is 11.6 ms away. Hot cues, memory cues,
the CUE point and the slip return are covered by pre-rolls and start instantly.

# Addendum 34 — RAM: what the player actually uses, and what the 64 MB box has to give

The soak's "84/85 MB peak RSS" raised the right question. Those two figures are the *test
process*: the sim's self-check loads the whole sequential decode of [track A's title] into memory to compare
against (417.8 s × 44100 × 4 B = 70.3 MiB) — scaffolding that exists only on the host. Measured
again with and without it, on the same 60-minute sessions (`ru_maxrss`, and since this addendum
the player's own `VmHWM` from `/proc/self/status`, which the sim now prints in its summary line
and the player in every `loaded …` log line):

| build | track session, with reference | track session, no reference | library session (37 LOADs, art, My Settings) |
|---|---|---|---|
| 32-bit static musl (`-target x86-linux-musl`, the box's pointer size and allocator) | 84.0 MB | **13.7 MB** | **15.3 MB** |
| 64-bit glibc (host) | 84.6 MB | 14.3 MB | 17.2 MB |

Where the ~14 MB goes (all sizes fixed at compile time, no growth over the hour):

| what | size | note |
|---|---|---|
| PCM window, 60 s stereo 16-bit | 10.1 MiB | `WINDOW_S 60`; the one big buffer, and the reason far jumps cost ≤ 1 period |
| cue pre-rolls, 16 × 24000 frames | 1.5 MiB | allocated lazily per cached cue (hot/memory/CUE/slip shadow) |
| key lock (WSOLA) input + scratch | 0.7 MiB | `in_cap = 4 s`, mono search copies |
| waveform (PWV5 colour + PWV3 mono + 3-band), beat grid, cues | 0.3–0.5 MiB | per loaded track |
| library arrays: 4096 tracks × 484 B, names, playlists, artwork rows | 2.5 MiB *virtual*, touched only as far as the stick's track count (178 tracks ≈ 0.1 MiB; a full 4096-track stick ≈ 2.4 MiB) | `calloc` → zero pages until written |
| MP3 frame index | 4 B per frame actually indexed (≈ 64 KiB for [track A's title]) | the `malloc` is sized for the worst case but untouched pages cost nothing |
| artwork decode | ≤ 0.4 MiB transient | 240×240 `_m.jpg`: planes + RGB; the file itself ≤ 768 KiB |
| framebuffer | 0.25 MiB | the sim's; on the box `/dev/fb0` is the LCDIF's own memory |
| binary + stacks + libc | ≈ 1 MiB | `mdj_player.armv5` is 256 KiB static |

**The one thing that scaled with the library was `export.pdb`.** `mdj_lib_load` read the whole
file into heap while parsing (1.1 MB for 178 tracks, ~6 KB per track, so ~25 MB for a 4096-track
stick — anonymous memory the kernel cannot reclaim on a box without swap). It now maps the file
read-only (`mmap(PROT_READ, MAP_PRIVATE)`) for the duration of the parse and unmaps it: the pages
are page cache, dropped by the kernel the moment it needs them, and the parse itself is unchanged
(the user's [the library's size]-track pdb parses identically on ARM under qemu). `malloc`+`read` remains as the
fallback if `mmap` fails, and the seven fixed arrays are now checked for allocation failure.

## The box's budget
From the image itself (`sbv2_pack` + `initramfs_rebuild`, stock 6.10 and ours):

| | stock | ours |
|---|---|---|
| physical RAM | 64 MiB | 64 MiB |
| kernel text/data in the vmlinux payload (10.86 MiB payload − 7.0 MiB gzip'd initramfs) | ≈ 3.9 MiB | identical |
| root filesystem, unpacked into RAM at boot (388 regular files, page-rounded) | 19.06 MiB | 19.38 MiB (+ player 256 KiB, two test tools, checker, build note) |
| left for everything that runs | ≈ 40 MiB | ≈ 40 MiB |

Of that ~40 MiB: init, syslogd/klogd, the checker shell and `cdmp_supervisor` are a few hundred
KiB together; the kernel's own dynamic needs (slab, page tables, the LCDIF framebuffer of
0.25–0.5 MiB, ALSA's 8 KiB of DMA buffers, USB/vfat page cache — reclaimable) a few MiB; the
player 14–16 MiB. **Headroom on the order of 20 MiB**, with nothing in the player that grows
with session length (60 minutes: 13.7 → 13.7 MB) and, after the pdb change, nothing that grows
with library size beyond the ~2.4 MiB track arrays. The 3.80 MiB stock `cdmp_next` and its
shared libraries stay in the image (the stock app remains reachable) but cost RAM only as the
rootfs pages they already are — they are not loaded unless the stock app runs.

What this does not tell us: the kernel's exact `MemTotal` (expect ≈ 59–60 MiB; `free` and
`cat /proc/meminfo` at bring-up), and how much the stock app uses — unknown without hardware. The
bring-up list has the check: play a track, browse, load artwork, then read the `rss … (peak …)`
figure from the player's `loaded` line on the console and `free`; anything over ~20 MB for the
player would mean this addendum is wrong somewhere.

Harness note: `ru_maxrss` from `wait4()` on a child the test runner forked is inflated by the
runner's own RSS at fork time (the kernel records the forked copy's high-water mark into the
child's `maxrss` at exec). After the determinism leg compared two 32 MB renders, Python's heap
was ~75 MB and a 13 MB player measured "75 MB". The soak now takes the player's self-reported
`VmHWM` and keeps `ru_maxrss` only as the fallback (qemu runs).

# Addendum 35 — what a gig needs: the stick pulled, the first boot without a console, and four CDJ behaviours

## The catch first: nobody loads the control driver for us
Reading the stock binaries again for the diagnostics work: `cdmp_next` itself does `insmod
/modexample.ko` and `mknod /dev/keyb c 254 0`, `/dev/vfd 253`, `/dev/fbuf 252`, `/dev/wheel 250`
(its strings, in that order); `cdmp_supervisor` makes `/dev/supervisor c 251 0`. No init script does
any of it — `rc.conf`'s services are `mount-proc-sys udev hostname depmod modules filesystems`, udev
only makes the fb/mtd/tty nodes and loads the USB storage stack. So with the stock app replaced, our
player would have started with no `/dev/keyb`: display and audio, no controls. The checker now does
exactly what the stock app does, right before starting the player (`lsmod` check, `insmod`, the four
`mknod`s with the stock majors — the dynamic ones this kernel hands out, 254 downwards), and only on
the path that starts our player: when stock is chosen the driver is left to the stock app.
`checker_test.sh` scenario 5 covers it. This would have been found at the first boot, as a dead
panel, but it is the kind of thing that costs an evening.

## USB hot-plug (no RAM buffering, by decision)
Before: the stick was mounted once; pulled, the music died when the window ran out, LOADs failed,
and re-inserting did nothing until a reboot. Now:
- every second the player checks the block device behind its mount in sysfs
  (`/sys/block/sda/sda1`; udev also removes the node) — no I/O to the stick;
- gone: the MP3 stream is marked offline (reads fail at once instead of hanging on a dead
  device), the library is freed, the mount lazily detached, cue/settings writes stay pending, the
  screen shows a blinking NO USB and a toast. **The deck keeps playing what the window holds**, up
  to 40 s ahead; when that runs out it pauses itself (toast). A far jump into undecoded audio while
  the stick is out no longer discards the window (the re-centre waits instead);
- back (any `/dev/sd[abc]`, so a re-enumerated stick is fine): remount, library reloaded, My
  Settings re-read, and the loaded track's file is reopened on the decoder thread (the bit
  reservoir rebuilt from the file at the current position) — if the stick came back within the
  buffered time nothing was audible at all, otherwise PLAY resumes at the exact frame it stopped.
- a read failure is no longer mistaken for the end of the track (it used to shrink the window's
  `total`), and the decoder idles instead of spinning while offline.
Verified in the sim (`testdata/sim_usb.txt`): a 5 s pull is bit-exact against the sequential decode
(self-check across it), the long pull pauses once at frame 2,246,398, PLAY resumes at that frame,
LOADs work after the re-insert; the library soak now pulls the stick 17 times an hour. Not
implemented, by decision: holding the track's file in RAM so playback survives a long pull — the
memory budget (Addendum 34) could take it, but the margin stays.

## First-boot diagnostics without a serial console
Put an empty file `MDJ_DIAG` in the root of the stick. At boot the player writes `MDJ/diag/<n>/`
(`mdj_diag.h`): dmesg, `/proc` (version, cmdline, cpuinfo, meminfo, mounts, partitions, devices,
interrupts, modules, iomem, mtd table, input devices, ALSA cards/devices/pcm), a `/dev` listing with
majors, sysfs attributes of fb0 / backlight / leds / input / sound / block / net / cpufreq /
the driver module, the checker log and syslog, `/etc/mdj_build.txt`, and `report.txt` with the
player's own view (unit-type ioctl, framebuffer geometry, whether `/dev/keyb` and ALSA opened,
library size). Then on the unit: the LED walk (every bit of the 14-byte map, 250 ms each, named on
the screen — film the panel), then 40 s of `/dev/keyb` recording with the screen asking for every
control (`input.txt`: one line per change, raw 43 bytes + decoded fields, timestamps). `MDJ_DIAG` is
renamed into the folder, so it runs once per request. Everything the bring-up list needs — keymap,
LED map, fader range, jog ticks, ALSA index, panel geometry, the driver's majors — comes back in one
stick round-trip. It reads `/proc`, `/sys`, the kernel log and the stick; no flash device node.

## Four CDJ behaviours that were parsed from My Settings but not acted on
- **EJECT/LOAD LOCK**: locked, a playing deck (or one braking) refuses a load, toast
  "LOAD LOCK: PAUSE FIRST"; from `MYSETTING.DAT` or `load_lock=1`.
- **Play mode CONTINUE / SINGLE**: the clock now reports the end of the track; CONTINUE loads the
  next track of the current list (the browse order — all tracks in the current sort, or the open
  playlist) and plays it, SINGLE stays at the end. From `play_mode` (0 continue, 1 single).
- **End-of-track alert**: under 30 s to go, the time display flashes red.
- **VINYL SPEED ADJUST**: `brake_ms` / `start_ms` (0 = instant, the old behaviour) and the My
  Settings mode (touch+release / touch / release): PAUSE in vinyl mode decelerates linearly over the
  brake time, then pauses; PLAY accelerates over the start time; PLAY during a brake spins back up;
  a released platter comes back to speed over the start time (modes touch+release and release). The
  ramps run in 64-frame (1.5 ms) steps. Not implemented: deceleration on the platter *touch* — a
  hand on the platter still stops the sound dead, as a CDJ with the TOUCH/BRAKE knob at minimum.
  `deck_test` [18] checks the ramps consume exactly half the source frames of their duration.
All four are in the soak's random sessions and in `testdata/sim_cdj.txt`.

## Seen on the way
- The rekordbox export's title order puts an `.m4a` next to [track A's title]: the library has AAC files
  (and could have FLAC/WAV/AIFF) that the player cannot play — MP3 only, so far. CONTINUE
  reports "cannot open" and stays. A real gap for a mixed library; AAC needs a fixed-point decoder
  (the box has no FPU), FLAC/WAV are cheap.
- glibc's allocator keeps freed 10 MB windows in its heap once its mmap threshold adapts (a one-time
  +8–10 MB step after a few LOADs on the host); musl, which the box runs, unmaps them — the soak's
  memory leg now measures the 32-bit musl build (16–17 MB over the hour, LOADs and pulls included).

# Addendum 36 — WAV, AIFF and FLAC

The player played MP3 only; a rekordbox export carries whatever the library has, and a DJ library
has AIFF (Beatport), WAV and FLAC in it. Now (`player/mdj_src.h`, one source API in front of the
decoders, which is what the PCM window and the player use):

| format | decoder | what is covered |
|---|---|---|
| MP3 | libmad through `mdj_mp3.h`, unchanged (rekordbox's time axis per case A–D) | |
| WAV | own reader | 8/16/24/32-bit PCM, 32-bit float (converted in integers — no FPU), mono/stereo (more channels: the first two), `WAVE_FORMAT_EXTENSIBLE`, odd-sized chunks, a `data` size of 0xFFFFFFFF |
| AIFF / AIFF-C | own reader | 8/16/24/32-bit big-endian, the 80-bit sample rate, AIFF-C `sowt` (little-endian, Apple) and `NONE` |
| FLAC | dr_flac 0.13.4 (public domain), integer s16 path, no stdio/Ogg/SIMD | 16/24-bit, mono/stereo, any rate |

Content is sniffed, not the extension — a rekordbox path is a hint, nothing more. Lossless files start
their axis at sample 0 (no encoder delay), which is where rekordbox puts t=0 for them, so the beat
grid, cues and waveform line up with no case analysis. AAC (`.m4a`) is recognised and refused with a
toast; everything else is tried.

**Sample rates.** The DAC runs at 44.1 kHz; the clock now carries a base ratio (source rate / output
rate, Q16) under the pitch and jog multipliers, so a 48 kHz file plays at the right speed through the
same resampler, and the window is sized in bytes (60 s at ≤ 48 kHz, 30 s at 96 kHz) to keep the RAM
budget of Addendum 34. Verified: 100 s of output consume 4.80 M frames of a 48 kHz FLAC, and its
output correlates 0.98 with the 44.1 kHz copy's at a 32-sample lag (two resamplers).

**Bit-exactness.** The sim's self-check now runs on WAV, AIFF, 24-bit WAV/FLAC, float WAV and AIFF-C
copies of [track A's title] made from the reference decode: every block rendered at 1.0 equals the reference,
across the stick pulls of the hot-plug session too (the offline/reopen protocol works for all
formats; FLAC gets a fresh dr_flac decoder on the new stream, the learned seek points stay). 8-bit and
mono copies decode as expected (quantised / mixed) and are not bit-exact by nature.

**FLAC seeking was the real work.** ffmpeg never writes a SEEKTABLE, and dr_flac's own search then
cost 340 reads / 1.4 MB per seek on [track A's title] — the window's back-fill does a seek every 0.2 s of
audio, so that would have starved it on a USB stick. `mdj_src.h` keeps a table of (sample, byte
offset) pairs learned from every seek: interpolation probes (16 KB reads, frame headers validated by
CRC-8 and the frame-number arithmetic) until the frame holding the target is known, then dr_flac is
handed a two-point seek table (that frame, the next known one) and only decodes forward inside one
frame. Result: 7 reads / 110 KB per random seek with dr_flac's cache at 16 KB (4 KB: 16 reads), 300
random seeks bit-exact on files with no seek table, and the table makes repeat seeks near earlier
ones cheaper still. Two traps on the way: dr_flac's fast paths (seek to the frame it is in, seek to
0 right after open) do not touch the file, so a probe must put the stream position back; and after a
reopen its cache belongs to the old stream — hence the fresh decoder.

**CPU** (ARM926 instructions per second of audio, qemu-counted): MP3 19.2 M, FLAC 6.8 M (88 % in the
Rice residual decoder), WAV 1.1 M. FLAC is lighter than MP3 on this box. The static player grew from
276 to 339 KB; 106 KB of the initramfs gzip cap remain.

**Tests**: `src_test` (73 checks on a written WAV/AIFF matrix + pairs: FLAC/AIFF vs WAV bit-exact,
seeks, outage) on host, 32-bit and ARM-under-qemu; the checked-in `testdata/synth_src.{wav,flac}`,
`synth_src48.flac`, `synth_src24.aiff`; verify makes FLAC/WAV/AIFF/48 kHz copies of the real track
with ffmpeg; the soak has a FLAC leg and loads a FLAC through the library ([track A's title]'s file on the stick
copy replaced by the FLAC under its `.mp3` name — content sniffing in anger).

**ID3 tags in front of lossless files.** Taggers (and, as it turned out, the content-credential
pipeline that touched this project's own fixtures) put ID3v2 tags in front of FLAC and WAV files.
The sniffer looks past an ID3v2 tag (syncsafe size, footer flag) for all formats; the WAV/AIFF
readers start at that offset; dr_flac is shown the stream from the `fLaC` marker on, because its
0.13.4 metadata reader assumes it sits at byte 42 after STREAMINFO and fails on a tagged file even
though it skips the tag itself. Tested with a tagged copy of the real FLAC and tagged WAV/AIFF.

Not done: AAC (needs a fixed-point AAC-LC decoder), Ogg/Opus (rekordbox does not export them), WAV
with more than two channels beyond taking the first two, DSD. A FLAC with a corrupt frame is
skipped by dr_flac's resync (silence for that frame), as libmad does for MP3.

# Addendum 37 — the hour-long run again, with everything from Addenda 35–36 in it: two more engine gaps

The 60-minute soak was rerun with the new generator (a vinyl brake/start time, load lock and play
mode on the sessions, stick pulls and a FLAC in the library session, a 20-minute FLAC leg). The
first pass failed the track session with **986 underruns** against 70 far jumps, in two clusters
of ~100 consecutive periods (minutes 12–13 and 31–33) — not new code, a different random walk
through the old window logic:

1. **A backward scratch that ran out of the bottom of the window.** The playhead sat a few hundred
   frames *under* the window, moving backward. Every miss asked for a re-centre; the re-centre put
   a tiny window just above the playhead and started filling *forward*; the next period missed
   again. One re-centre per period for as long as the scratch lasted, ~100 of them. Now a playhead
   less than 2 s under the window is a *back-fill* (the decoder's priority order starts with it), not
   a re-centre.
2. **The same, with a full window.** After a hot cue into a slip session the playhead landed 6,000
   frames under a window that was already 60 s long: the back-fill had no room, the re-centre was
   (now) suppressed — a stall. The back-fill now gives up the newest frames at the top of the
   window first (the ring slots it is about to overwrite anyway).

With both: 42 underruns in the 60-minute track session (70 far jumps), 10 in the 20-minute FLAC
leg (24), 23 in the library hour (58 far jumps, 37 loads, 17 stick pulls), ASan/UBSan/LSan clean,
ARM under qemu bit-exact, 17 MB peak RSS in the 32-bit build. The stream test's own underrun
counts are unchanged (1 and 3). `player/soak_report/` holds the run.

What the soak cannot see is still the device: the decoder thread's real speed on the ARM926 and
the USB stick's seek latency (Addendum 36's ~110 KB per FLAC seek) decide whether a far jump costs
one period or two.

# Addendum 38 — the brick question, asked again — and what the driver's write/ioctl code really does

Sander's question before the final check run: "nothing would have bricked, right?" The answer is the
same as Addendum 30's — no. Re-audited on the current tree: the player, the checker and the diagnostics
open no `/dev/mtd*`, `/dev/ubi*` or `/dev/mem`, run no `flash_eraseall`/`nandwrite`/`ubi*`, never call
`reboot`/`poweroff` (only `sync()` and the stock `program_was_reboot` flag file), and the image builder
leaves the kernel region byte-identical to stock. The only persistent state the player touches is the
USB stick. A brick would still need an unbootable SB stream, and that path is exercised by flashing the
unmodified stock 6.10 first.

But answering it properly meant reading `modexample.ko`'s `device1_write` and `device1_ioctl` instruction
by instruction instead of trusting the earlier table, and that turned up a class of bugs the sim can
never see — the player's **output protocol** was wrong on four counts. None bricks; every one would have
made the first boot of the player on the real unit a failure.

## The 14-byte `/dev/keyb` record is SET / CLEAR / mux, not a bitmap
`device1_write` insists on exactly 14 bytes, then: u32 at 0 → if nonzero `leds_set(mask)` (`activeLeds |=
mask`, `spi_send_leds24`); u32 at 4 → if nonzero `leds_clear(mask)`; u32 at 8 unused; **s16 at 12 →
compared with `prevUsbMuxState` (initially 5) and, if different, `usb_mux_set(v)`: 1 = MSD = the front
socket = the stick, 0 = MIDI = the rear PC socket** (GPIO 27, polarity by unit type; a plain GPIO write,
no pulse). The old `mdj_output.h` wrote the wanted LED state as one 32-bit bitmap with the rest zero:
- a 0 in the mux field on every record → `usb_mux_set(0)` on the first LED write → **the stick drops off
  the bus** the moment the player lights its first LED. The hot-plug code of Addendum 35 would then have
  dutifully reported "USB REMOVED" ~40 s later.
- a bitmap over a set/clear driver → LEDs latch on (nothing ever lands in a CLEAR mask); the PLAY blink
  would have ended with every LED lit.
Now (`mdj_output.h`): the first flush sends SET = wanted, CLEAR = ~wanted; later flushes send the
difference; every record carries mux = 1 (MDJ_USB_MSD) unless a PC mode asks otherwise; the LED walk
lights one bit per record. `ledproto_test` replays the records through a model of the driver's state and
mux comparison (51 checks; host, 32-bit, ARM under qemu).

## The ioctl table was wrong in eight places — the outputs would have stayed silent
Walking `device1_ioctl`'s dispatch tree and resolving its literal pool and `printk` strings
(HARDWARE-ABI.md has the full table):

| what | believed | actually | the consequence on the unit |
|---|---|---|---|
| ext-mute | 0x4004EB00, "1 = live" | **0x4004E600, 1 = MUTED** (GPIO 15 low — also the module-load state), 0 = live | the player sent 0x4004EB00 = `IOCTL_SET_TOUCH` (GPIO 53, the jog touch supply, already 1) and never touched the mute: **no sound, ever** |
| DAC fix | – | 0x4004DF00 `IOCTL_SET_AUDIO_FIX_DAC_ERROR` (AUDIOOUT_CTRL DMAWAIT_COUNT) | not sent |
| HP amp power | – | 0x4004FE00 ("audio out enabled/disabled") | not sent: amp down |
| HP hold-to-ground | – | 0x4004FD00 ("tied to GND/bias") | not sent: output clamped |
| LED set | 0x4004F500 | 0x4004F000 (F100 clears) | unused by the player |
| USB mux ioctl | 0x4004E600 | 0x4004F400 | unused |
| slip blink start/stop/adjust | FC00/F700/FD00 | F500/F600/F700; **START reads a 13-byte struct through the raw user pointer** | the old helper passed an integer: a kernel oops (and with `kernel.panic=1`, a reboot) had anyone called it. Removed |
| recovery mode | 0x4004EA00 | **0x4004FB00** — RTC PERSISTENT1 bit 1, the boot ROM's persistent recovery flag | never sent, now listed by number as never-send |

How the ext-mute polarity was settled: the stock app's wrapper (`cdmp_next` @0x5b968) is called with 1
at the top of `main`, with 1 right before the USB-mode `rmmod`/`modprobe` dance, with **`state - 3` after
`snd_pcm_state() == 4` (XRUN)** — i.e. 1 on an xrun — and with 0 in the stream code once there is data
to play. Mute on xrun, live when streaming: 1 is mute. The call with 1 at the top of `main` sends nothing: the wrapper
issues E600 only when its argument differs from its cache (.data 0x2dccbc, 1 at load), so the stock app does not mute at its
start, and the outputs are muted then only from the driver's load state (AUD-7, Addendum 57; this sentence said "mute on
start" until Addendum 58's sixth review, critic-5). `extmute_init` drives GPIO 15 to 0 = `extmute_set(1)`: the box boots
muted.

## The stock app's audio power-up, now replayed
`cdmp_next`'s audio open (@0x4b25c, `./stream/OutputStream.c`): `snd_pcm_open("hw:1,0")` — **card 1
first**, and that is the DAC (the DAC fix and the amp sequencing happen on it); hw params S16_LE/2 ch/
44100, period 294, buffer 9 × 294; then a **"settle" signal**: 8192 frames of +32767 followed by an
8191-frame linear ramp to 0 (`(int)(float)((double)(float)i * (-32767.0/8191.0) + 32767.0)`, the constant
is the double `0xC0100060_03001801` in the binary), written as 64 chunks of 256 frames; after the 31st
chunk — ~180 ms in, on the plateau — "audio out enabled" (FE00 = 1) and "tied to bias" (FD00 = 0). The
ext-mute stays engaged through all of it; it is released when the stream runs. Then `hw:0,0` is opened
and streamed too (the digital out). Presumably this is how Gemini got a pop-free power-up out of the
i.MX23's capacitor-less headphone amp; whatever the analogue reason, the player now does exactly that:
ext-mute 1 → open → DAC fix → settle (with the two ioctls after chunk 30) → silence → ext-mute 0 after
0.3 s of clean output → ext-mute 1 on an xrun and live again after 0.3 s clean (as stock) → ext-mute 1 at
exit. `mdj_alsa_settle()` is bit-exact against the stock arithmetic (checksum in `ledproto_test`).

**Which ALSA card.** The player opened `pcmC0D0p` on the assumption "the codec is card 0". The stock
app's choice says card 1 is the DAC. `mdj_alsa_pick()` reads `/proc/asound/cards`: a card whose line
says dac/adc/devb/codec is the DAC, one saying spdif/usb is not; two unrecognised cards → card 1 like the
stock; one card → that one. The other playback card becomes a non-blocking **mirror** fed the same
periods (the digital out, as stock; a dropped mirror period can never stall the audio thread). So the
analogue output gets audio whichever way the cards are numbered. `--pcm`/`--pcm2` override, the
diagnostics dump already carries `/proc/asound/cards`. The kernel's card names (from the vmlinux strings)
are "mxs adc/dac" (`mxs-adc-audio`, "MXS ADC/DAC Audio Codec") and "mxs spdif" (`mxs-spdif`, "MXS SPDIF
Audio Transmitter") — both are recognised.

**Whether `/dev/snd/pcmC1D0p` exists at all.** The stock init (`/etc/rc.d/init.d/udev`) mounts a fresh
tmpfs on `/dev`, makes console/null/fb0/mtd0/mtdblock0/urandom/ttyAM0/ttySP1/ttySP2 by hand, starts
`udevd --daemon` and has `udevtrigger` **commented out** — boot-time events of the built-in sound cards
are never replayed, `/etc/hotplug.d/default/default.hotplug` is a `#!/bin/bash` script on a box without
bash, and the initramfs carries no static `/dev/snd`. alsa-lib wants `/dev/snd/pcmC%iD%ip`, so something
on the box makes those nodes, and from the image alone I cannot say what (a kernel patch, or a udev
build that scans sysfs at start). The player no longer cares: `mdj_alsa_ensure_node()` reads
`/sys/class/sound/<name>/dev` ("116:48") and makes the node when it is missing, and the checker does the
same for every `pcmC*`/`controlC*` sysfs entry before anything starts (`checker_test.sh` covers it).

## The checker loads the driver first
`usb_mux_init` (module load) is what puts the front USB socket on the bus. The checker used to peek at
the stick (for `MDJ_STOCK` / `MDJ/mdj_player`) before `insmod` — on a unit whose mux rests on the PC
socket the stick would never have been seen at boot. Now `insmod` + `mknod` are the first thing it does,
on the stock path too (the stock app's own insmod then fails with "File exists", as it already does on
every respawn). `checker_test.sh` asserts the order.

## What this says about the method
Everything above was invisible to 98 passing checks because the checks modelled the hardware the way the
code did. The driver is GPL and unstripped: its code is the specification, and the stock app's use of it
is the second witness. The two now agree with the player, and `ledproto_test` keeps them agreeing.

# Addendum 39 — debugging over the LAN: a network daemon, hot-deploy, and no reflash per iteration

Sander asked whether the debugging could happen over the LAN instead of pulling the stick and reflashing
every iteration. Yes — and the box is better equipped for it than I expected.

## What the stock firmware already gives us
Reading the stock kernel strings and rootfs (the 6.10 image's initramfs):
- The kernel has **full TCP/IP** and **USB-Ethernet drivers built in**: the ASIX `asix` driver (AX88772 /
  AX88178 / AX8817x) and the `usbnet` framework, plus `devpts`/Unix98 ptys. The LINK port on an MDJ-900
  is a LAN9500 (`smsc9500.ko` / `smscusbnet.ko` ship in the rootfs and are the stock LINK feature, which
  is NFS-based).
- `udhcpc`, `zcip` (link-local 169.254.x), `ifconfig`, `ip`, `telnetd`-less BusyBox but `nc` is present,
  and a `/zcip.script` + `link_init.sh` the stock udev calls on `eth0`/`usb0`.

So two hardware routes, no soldering:
1. **The LINK port**, where the model has one (MDJ-900). It comes up as `usb0`, renamed `eth0` by the
   stock udev rule.
2. **A cheap AX88772 USB-Ethernet dongle** on a hub in the front USB port, next to the music stick. This
   is the route for an **MDJ-500**, which has no LINK port. The driver is in the kernel already.

## The daemon: `mdj_netd` (player/mdj_netd.c)
One static ARM binary (67 KB), baked into the image at `/usr/bin/mdj_netd`, **started by the checker only
when a file `MDJ_NET` sits in the root of the stick at boot**. Off by default, because it hands a root
shell to anyone on the LAN — fine on a home network for bring-up, not something to leave on. Services, on
a configurable base port (default 7000):

| port | service | what it is |
|---|---|---|
| TCP 7000 | shell | a root `/bin/sh` on a pty. `telnet BOX 7000` (full-screen: `top`, `vi`) or `nc BOX 7000` (raw). Telnet is detected from the client's first byte (IAC) and minimally negotiated (echo/SGA), so both work on one port. |
| UDP 7001 | beacon | a broadcast every 2 s: `MDJ-NETD 1 unit=.. ip=.. build=.. up=.. player=.. base=..`, so `mdj_net.py find` names the box's address — no router-table hunting. |
| TCP 7002 | log | the tail of the checker log, the player log and `/syslog.log` (where the stock klogd writes the kernel messages), 16 KB of backlog then live, each line tagged with its source. |
| TCP 7003 | files/control | one request line: `GET path` / `PUT path size` / `LS path` / `RESTART` / `KILL` / `SHOT` / `DMESG` / `PING`. |

`mdj_netd` also watches `/sys/class/net`: when an `eth*`/`usb*` interface appears it runs `udhcpc`, and if
no DHCP lease arrives in 25 s it falls back to `zcip` link-local (what a direct PC↔box cable needs). It
makes `/dev/ptmx` and mounts `devpts` itself if the stock init did not. It never opens a flash device —
everything lives in `/tmp` (RAM).

## The point of it: hot-deploy, no reflash
The slow loop was: cross-compile → `build_player_fw.py` → rename to `cdmpnext_update_6.10.gci` → FAT32
stick → SHIFT+USB → wait for the NAND write and reboot. Now:

```
mdj_net.py deploy BOX player/mdj_player.armv5
```

`PUT`s the binary to `/tmp/mdj_player.override`, arms it (chmod +x), and `RESTART`s — which SIGTERMs the
running player. The checker's respawn loop prefers `$OVERRIDE` when it is executable, so the next spin
runs the just-pushed build. The override lives in RAM, so it persists across player restarts but a power
cycle brings back the baked player. And a **safety net**: if the override crashes three times early, the
checker deletes it and falls back to the baked player (not the stock app) — a bad push can't wedge the
box, you just lose the override. The only time you reflash now is to change the baked fallback itself.

Screenshots come over the wire too (`mdj_net.py shot out.png` reads the visible framebuffer page and
converts RGB565→PNG on the PC), and `mdj_net.py diag BOX dir` pulls the whole bring-up set — the logs,
dmesg, the `/proc` and `/sys` entries, `/proc/asound/cards`, a screenshot — in one call, the same set the
`MDJ_DIAG`-on-stick capture writes, but without touching the stick.

## The PC client: `tools/mdj_net.py`
Standard-library Python (PIL only for PNG, else it writes a PPM). `find` / `shell` / `log` / `ls` / `get`
/ `put` / `deploy` / `restart` / `kill` / `shot` / `dmesg` / `diag`. `shell` goes raw-terminal on a Unix
PC; on Windows (or anywhere) plain `telnet BOX 7000` is equivalent.

## Tested
`netd_test.py` starts the daemon on loopback (`--no-net`, `--beacon-addr 127.0.0.1`) and drives every
service: PUT/GET byte-exact with the atomic-rename staging, LS, the log backlog + a live append across all
three logs, the beacon's fields, a framebuffer `SHOT` against a synthetic 480×272 RGB565 buffer compared
pixel-for-pixel, `DMESG` (OK or a clean refusal under a container's `dmesg_restrict`), `RESTART` actually
SIGTERMing a process whose `comm` is `mdj_player` and arming the override, and the shell running a command
on the pty in both raw and telnet framing. Green on the host build and on the ARM build under qemu.
`checker_test.sh` gained three scenarios: the daemon starts only with `MDJ_NET` (and exactly once, surviving
respawns), a deployed override is preferred at the next start, and an override that crashes 3× early is
dropped back to the baked player. verify.sh runs all of it (host, ARM-under-qemu). The image rebuild with
`mdj_netd` baked leaves 65 KB of initramfs gzip headroom.

**Still the device's call in the end.** This is all the stock kernel's own networking; what I can't test
here is the specific dongle's enumeration or the LINK port coming up on real silicon. The beacon and
`dmesg`/`/proc/net/dev` over the daemon will say immediately whether the interface and DHCP came up; if the
daemon itself never beacons, the stick's `MDJ_DIAG` capture (serial-console-free, Addendum 35) is still the
fallback.

# Addendum 40 — "how sure are we it works?", and the no-risk pre-flight that answers it on hardware

Sander asked how confident I am that everything works, given it is all built from the stock image and
tested in emulation. Honest answer: high for the data layers (rekordbox parsing, decode — tested against
his real exports and independent parsers), lower for anything that first meets the real hardware. Two gaps
stood out as worth closing *before* the player image ever owns the boot, and both can be tested with no
brick risk.

## The two gaps
1. **The real kernel.** Every ARM test runs under `qemu-arm-static`, which uses the host's modern kernel.
   The box runs Linux 2.6.31 (2009) on an ARM926EJ-S. musl-static binaries lean on things qemu never
   exercises against an old kernel: the ARMv5 kuser helper page that `__sync_synchronize` compiles into,
   `SCHED_FIFO` for the audio thread, `CLOCK_MONOTONIC`, sub-ms `nanosleep`. None of our tests has ever run
   on 2.6.31.
2. **The checker has no fallback of its own.** Player *crashes* are covered — the checker falls back to the
   stock app, and the SHIFT+USB updater lives in the stock app. But the player image replaces the stock
   startup script (`cdmp_next_checker.sh`) with ours. If **ours** fails before it launches anything, the
   stock app never starts, and the easy way back is gone.

## Is gap 2 a brick?
Not a true brick — a *soft brick*. Nothing we flash writes to NAND outside the SB image, the bootloader and
kernel stay intact, and the i.MX23 mask ROM has a USB recovery mode nothing can overwrite. So the unit is
always recoverable in principle. But from the user's side it would *look* dead: powers on, nothing usable
starts, no updater. Recovery would mean opening the unit — a USB-serial console on the debug port (the stock
init starts a shell on the console), or the SoC's USB recovery mode loading the stock image over USB. We do
not yet know where either is on the MDJ-500's board. So gap 2 is worth removing by testing, not by nerve.

## The pre-flight: validate both, with the stock app still in charge
The instrument image (`build_instrument_fw.py`) already is "stock, plus a backgrounded logger appended to
`rc.local`, writing to any inserted stick" — the kernel and `cdmp_next` byte-identical, so it boots iff
stock boots, and `rc.local` runs as a child of init so even a broken one can't stop the boot. It now also
bakes in two files **under non-boot names** (the stock `cdmp_next_checker.sh` is untouched, so stock still
owns the boot) and the logger runs them once per stick:

- **`mdj_probe`** (`player/mdj_probe.c`) — a small static binary built with the *player's* toolchain and
  flags, exercising the player's startup-critical syscalls and printing one line each: `uname`,
  `CLOCK_MONOTONIC` advancing, `nanosleep` resolution, the SPSC ring's `__sync_synchronize` across two
  threads in a lockstep handshake (the ARMv5 barrier helper), `SCHED_FIFO` (a WARN, not a fail, if the box
  denies it — the player still runs, just not real-time), `mmap`/`mprotect`, sockets, a 12 MB alloc+touch
  (the PCM window's size). It opens no control or flash device and starts no audio, so it is safe while the
  stock app owns the hardware. If it runs and every line says OK, a binary from our toolchain runs on the
  box — gap 1 answered. **It is not the player**, just a representative of its syscalls.
- **`mdj_dryrun_checker.sh`** — `mdj_checker.sh` itself, run with `MDJ_DRYRUN=1`. That mode (new) parses the
  whole script under the box's real BusyBox `ash`, computes the decision it *would* take, prints it, and
  exits 0 — no `insmod`, no `mknod`, no `mount`, no `exec`. Plus `sh -n` for a pure parse check. Together
  they answer gap 2's prerequisite: the box's real shell both parses our checker and runs its logic. (The
  box's BusyBox has no `uname` applet — the dry run reads `/proc/version` instead; `checker_test.sh` runs
  this path under the exact 63-applet set and the static applet audit caught the `uname` slip.)

The logger writes it all to `MDJ_DEBUG/`: `probe.txt`, `checker_syntax.txt`, `checker_dryrun.txt`, plus the
new `/proc/asound/cards`, `/sys/class/sound/*/dev`, and `/sys/class/net` dumps that also feed the audio-card
and LAN-route questions. Pull the stick, read the files, and only then decide the player image is safe to
flash. If the probe is clean and the dry run decides correctly, every remaining risk is a recoverable one.

## What is proven vs. pending
`mdj_probe` and the dry run pass on the host, and `checker_test.sh` covers the dry-run decision and its
applet set. The ARM-under-qemu legs could not be re-run here: `qemu-arm-static` in this container
intermittently cannot set up the 32-bit guest address space for our larger static binaries (they exit 1
with no output, while a trivial binary runs) — the same binaries ran green under working qemu earlier the
same day. Rather than let that report false failures, `verify.sh` now health-probes qemu with a real test
binary and **skips** the ARM-execution legs (not fails) when it can't run, while still checking every
cross-build. The real confirmation of gap 1 is the probe's output on the actual unit, which is the point of
the pre-flight.

## Confidence, by layer (unchanged by this addendum, stated for the record)
Rekordbox data and decode: high (hardware-independent, tested on real exports). The image boots / the
updater accepts it: high (kernel byte-identical, packer round-trips the stock file). Checker + fallback:
high (tested to the box's applet set; the dry run adds a real-hardware parse). Player starts + draws: medium
(the 2.6.31 kernel and the panel geometry are the risks). Audio on the first try: roughly even (the DAC
card, the mute/amp/settle sequence, the boot volume all have to be right). Buttons/LEDs: wrong on the first
boot by design (placeholder bit maps) until the `MDJ_DIAG` walk fills them in, high after. Nothing here has
run on the real box yet; the pre-flight is how the first boot stops being a guess.

# Addendum 41 — "run the whole soak and a full test suite from every aspect": five bugs, one of them a soft-brick

The ask was to exercise the project from every angle at once — the long soak across many seeds, plus a test
pass that hits every layer — and to fix whatever fell out. It fell out in five places. One of them would
have soft-bricked the unit. The others were an audio glitch, a mis-counted statistic, a builder that would
not run, and a test judge that cried wolf. All five are fixed; everything was rebuilt and re-run green, and
both shipped images were regenerated from the corrected sources.

## The one that mattered: the fallback checker could not run on the box
`mdj_checker.sh` is the safety net — it launches the player, watches it, and on repeated early exit restores
the stock app so the unit is never left dark. It is the single thing that makes a bad player image a
recoverable event instead of a brick. It was written and syntax-checked under this container's `/bin/sh`,
which is **dash**. The box's `/bin/sh` is **BusyBox 1.15.0 `ash`, built without arithmetic expansion** — and
dash had silently accepted the very construct the box rejects. Every `$(( … ))` in the script (the retry
counter, the uptime maths) is a **parse-time** syntax error under the box's ash. A parse error is not a
runtime stumble it can recover from: the whole script aborts before its first line runs, the player is never
launched, the stock app is never restored, and the unit boots to nothing. That is the soft-brick the
pre-flight (Addendum 40) was built to catch — and here it was, in our own safety net.

Found by stopping the guesswork and running the checker under the **real extracted BusyBox** (`ash -n`, and
the scenarios in `checker_test.sh` against the box's exact 63-applet set). The rewrite removes arithmetic
entirely: the early-exit retry counter is a string that grows a character per failure (`fails="${fails}x"`),
the peek loop is an explicit word list (`for i in 1 2 3 4 5 6 7 8`), and the early-exit timer is a backgrounded
`sleep` whose liveness is tested with `kill -0`, not subtraction. The same real-BusyBox run caught a second
box-ism in passing: the dry-run mode had called `uname -sr`, and the box has no `uname` applet — it now reads
`/proc/version` with the `read` builtin. The checker that ships in the player image, and the dry-run copy baked
into the instrument image, are byte-for-byte this corrected script.

## The other four
- **Window dead-band underrun loop (`mdj_pcm.h`, `mdj_deck.h`).** One soak seed logged 62 window underruns in
  a row where every other seed logged a handful. Cause: when the platter is dragged backward with slip on, the
  re-centre logic nudges the read window forward by exactly its 8-frame offset; a backward drift of exactly
  that size landed the window back on `base` every period, and the strict `<` dead-band test read it as "at the
  edge, re-centre again" forever. Fixed by making the dead-band tests inclusive (`<` → `<=`) so a drift that
  lands *on* base is inside the band, not on its lip. A companion fix in `mdj_deck.h`: when the engine stops
  mid-chunk it now zero-fills the rest of that chunk and breaks, instead of being re-called and counting the
  same underrun twice.
- **Builder would not import (`build_instrument_fw.py`).** An em-dash (U+2014) had crept into a `b'''…'''`
  bytes literal — the backgrounded logger text — which is a `SyntaxError`: the instrument-image builder would
  not even start. Caught on the first import by `instrument_logger_test.py`. Fixed to ASCII.
- **Soak judge cried wolf (`soak_seeds.py`).** One library-mode session "failed" because it ended with the USB
  stick pulled — which is correct player behaviour, not a fault. The judge now recognises a session that ends
  mid-pull (it expects one fewer re-open, and skips the settings-persist check when the stick is out at the
  end).

## Hardening the pass turned up (not failures, but worth closing)
- **The audio ring is now C11, not hopeful.** The lock-free SPSC ring between decoder and audio thread used
  `volatile` plus `__sync_synchronize()`. That happens to work on this uniprocessor, but it is not a C11
  happens-before relationship, and ThreadSanitizer rightly flagged it. Rewritten to `__atomic` acquire/release
  with a single writer per index — which lowers to the *same* ARMv5 instructions (no `ldrex`/`strex`, no
  `libatomic`) while being correct by the memory model. TSan is now clean on the ring with **no** suppression.
- **`mdj_keylock.h` OOM.** `-fanalyzer` found the WSOLA init using its scratch buffers before checking the
  callocs succeeded — a null-deref if the 64 MB box is out of memory at init. The null check now precedes
  first use.
- **`mdj_netd.c` startup fd leak.** `-fanalyzer` found an error path that returned without closing the sockets
  it had opened. Benign at process exit, closed anyway.
- **`-fwrapv` across every audio build.** UBSan on a corrupt FLAC caught dr_flac's LPC prediction sum
  overflowing a signed `int` — defined-but-wrapping is what the decoder intends, undefined is what C says.
  `-fwrapv` makes both decoders' signed overflow defined two's-complement wrapping; it is now on every host,
  32-bit, and ARM build of anything that links libmad or dr_flac. Harmless to correct code.
- **`keylock_test` is leak-checked now.** It allocated its signal buffers and the WSOLA state and never freed
  them, so it could only run with LeakSanitizer off. It now frees everything (which also exercises
  `mdj_wsola_free`), runs clean under LSan, and rejects an out-of-range tempo argument instead of overflowing
  its output buffer.

## Every aspect, and the risk each one answers
- **Soak breadth — 40 sessions, 0 failures.** 60 simulated minutes each across 16 track seeds, 16
  library/USB-churn seeds, 4 FLAC seeds, and — the valuable part — the track and library paths run again under
  AddressSanitizer. The **library-mode ASan** session is the one that matters: it pulls and re-inserts the
  stick, reopening and re-decoding the library, which is exactly where a use-after-free or a leak would live.
  Clean. (40 simulated DJ-hours in 988 s of wall time.)
- **Sanitizer sweep — 16/16.** ASan+UBSan on every runnable harness not already covered: `src_test`,
  `mysetting_test`, `ledproto_test`, `keylock_test`, `resample_test`, `jog_test`, `ui_test` (against the real
  export), `axis_test`, `mp3seek_test`, `mdj_probe`, and `mdj_netd` end-to-end over loopback. The two
  on-box hardware probes (`mdj_input_test`, `mdj_output_test`, which open `/dev/keyb`) have no host runtime, so
  they are compile-clean under the sanitizer flags.
- **Audio-reader fuzz — 500 mutations per format, no crash.** `src_fuzz` drives the real `mdj_src_open →
  decode → seek` path with truncations, byte flips, absurd length/size fields, trashed headers, and a huge
  claimed ID3 tag, across WAV/AIFF/FLAC. A corrupt file on a DJ's stick must reject or play garbage — never
  fault. It never faults.
- **Thread-race check — the gate is real.** TSan passes the ring with no suppression; the PCM window handoff
  is suppressed as uniprocessor-correct-by-design, and the suite proves the gate still bites by confirming TSan
  *does* flag the window when the suppression is removed.
- **Old-kernel syscall audit — nothing the 2009 kernel lacks.** Every syscall the player, probe, and netd
  actually issue under qemu was checked against the Linux 2.6.31 ARM EABI table. The only call newer than the
  box's kernel is musl's `clock_gettime64`, which musl itself falls back from to the legacy `clock_gettime` on
  `-ENOSYS`. This is the concrete answer to "will a 2026 musl binary make a syscall the box can't serve": no.
- **The checker on the box's real shell.** `checker_test.sh` runs the dry-run decision and the fallback logic
  under the extracted BusyBox `ash` with the box's 63 applets — the test that caught the soft-brick, now a
  standing gate.
- **Static analysis + PC client + logger.** `-fanalyzer` on the smaller translation units (the full player TU
  is dominated by the 500 KB dr_flac/libmad headers and times out — run on the test TUs instead);
  `netclient_test.py` drives `mdj_net.py` find/ls/get/put/deploy/shot/dmesg/diag against a loopback netd the
  way it is used from the PC; `instrument_logger_test.py` runs the baked rc.local logger under both dash and
  real BusyBox.

## The harness had to run clean too
`verify.sh` itself carried two bugs that this pass exposed — the test suite is only as good as its ability to
run to the end. The new audio-reader-fuzz and TSan legs referenced `$MAD` (the libmad source list) before it
was defined, so under `set -u` the whole run aborted a third of the way through with `MAD: unbound variable`;
the definition is hoisted above its first use now. And the instrument-logger leg named
`instrument_logger_test.py` relative to the current directory, but §3 onward runs from `player/` while that
test lives at the project root — it is referenced by its root path now. With both fixed, the suite completes
at **118 checks, 0 failures, 0 skips** (qemu was healthy this run, so even the ARM-under-qemu self-check and
syscall audit ran rather than skipping).

## One documented non-finding
Under `-O1 -g` with ASan inlining (and at `-O2`), GCC emits `-Wstringop-overflow` in libmad's `layer3.c`:
`sdctII` calls `fastsdct(tmp, &X[1])` where `X[18]` has 17 ints left from index 1, while `fastsdct`'s
prototype declares `y[18]`. GCC assumes all 18 declared ints are written; the `&X[1]` path does not write
`y[17]`. Proven benign three ways: the redzone-instrumented ASan decode of real MP3 frames (300 seeks + full
sequential decode through this exact IMDCT path) reports zero out-of-bounds; the warning is **absent in the
shipping ARM `-Os` binary**; and libmad is never compiled with `-Werror`, so it breaks no build. Upstream
libmad, untouched — modifying a hand-optimised IMDCT to silence a static-analysis note would risk the
bit-exactness the whole decode chain depends on.

## Images regenerated
Both shipped images were rebuilt from the corrected sources (the player binary changed with the `mdj_pcm.h` /
`mdj_deck.h` / `mdj_audio.h` / `mdj_keylock.h` fixes and `-fwrapv`; the checker and probe changed), so both
hashes move:
- `mdj_instrument.gci`  `d3f82fb44eb44f25…` → `ea272e9a1f2a1209…`  (bit-reproducible: a second build is
  byte-identical; the kernel and `cdmp_next` remain byte-identical to stock)
- `mdj_player.gci`  `3b5542f9432455bc…` → `98113ac7e1a91171…`  (carries a build timestamp in
  `etc/mdj_build.txt`, so it is not bit-reproducible by design; `verify.sh` checks it re-unpacks to `RESULT:
  OK`, not a fixed hash)
- baked ARM binaries: `mdj_player.armv5` `af6ab00bbfa23aba…`, `mdj_probe.armv5` `0a52ad0d4338791a…`,
  `mdj_netd.armv5` `70e8357c3a138489…` (all static ARM EABI5, `-fwrapv`)

## What this changes, and what it does not
The recoverability guarantee is now firm where it was quietly broken: the fallback checker actually parses and
decides on the box's own shell, proven against the real BusyBox and its applet set, and the dry-run copy in the
instrument image lets the box confirm it before anything is flashed. The "old kernel" worry has a concrete
answer in the syscall audit. The decode and data layers were already strong and are now fuzz- and
sanitizer-hardened against corrupt sticks and race conditions.

What has **not** changed: nothing here has run on real hardware. "Audio on the first boot" (the DAC card, the
mute/amp/settle sequence, the boot volume) and "the player draws on the panel under the 2.6.31 kernel" are
still the open risks, and they stay open until the MDJ-500 is in hand. The pre-flight exists precisely so the
first boot answers them with files on a stick instead of a guess. This pass did not move those; it made sure
that when the first flash happens, a mistake in our own code leaves the unit recoverable rather than dark.

# Addendum 42 — soft-bricking and the boot sequence, taken apart end to end

The ask: another full soak and test run, "especially focus on avoiding soft bricking and to make the boot sequence
work fully correct". The answer came in three layers — the image the boot ROM loads, the scripts init runs, and the
player those scripts start — and two independent adversarial reviews, each of which found something real. Everything
below is fixed, tested under the box's own BusyBox, rebuilt into both images and gated in `verify.sh`.

## Layer 0 — the image itself: a hard-brick bug in our packer (found first, fixed first)
An independent check of the SB v2 boot stream found that `sbv2_pack.py` wrote the rewritten kernel LOAD command's
per-command checksum as a **plain sum** of bytes 1..15. The i.MX23 format is **`0x5a + sum`** (elftosb, Rockbox
`sbtools`, and all 91 commands in the stock image agree), so the ROM would most likely have refused our image after
the updater wrote it — a hard brick, recoverable only through USB recovery mode. The same path also left the stock
file's SHA-1 trailer in place instead of re-encrypting the new one. The "byte-identical round trip" self-test could
not see it: an unmodified repack copies the checksum rather than recomputing it. The user was told not to flash
either image until it was fixed.
- `sbv2_pack.py` is now the single place the ROM's rules live: `cmd_checksum` (0x5a-seeded), `sb_crc`
  (CRC-32/MPEG-2 over the block-padded data), `fix_load` (CRC, then checksum, in that order), `validate` (header
  SHA-1, DEK unwrap with the zero KEK, every command's checksum and opcode, every LOAD's CRC, the trailer, the size
  field) and `pack` (same-size only; re-encrypts; recomputes the header SHA-1 and the trailer; **refuses to return**
  an image that fails `validate`). `--selftest` now includes negative tests: a plain-sum checksum and a stale trailer
  are both caught. `--check IMG…` runs the rules over any image.
- Both builders call `fix_load`; the instrument builder now exits nonzero on any verification failure (it used to
  print FAILED and exit 0).
- `tools/imgverify/` — a second opinion that shares no code with ours: Rockbox's own `sbtoelf` (two revisions) and a
  tomcrypt `sbsecdump` check what the ROM checks; the Linux **2.6.31** `unpack_to_rootfs()` + inflate, vendored and
  built on the host, unpacks the initramfs exactly as the box's kernel will and the tree is compared member by member
  (last writer wins). Offline, deterministic, a hard gate in `verify.sh`.

## Layer 1 — the boot scripts
### What stock does at boot (now matched)
inittab runs `/usr/bin/cdmp_next_checker.sh` **once** (`::once:`; nothing ever restarts it). cdmp_next itself runs
`udevtrigger` first, then its driver-init table — `smscusbnet.ko`, `smsc9500.ko TurboMode=0`, `modexample.ko`,
`mknod /dev/keyb c 254 0`, `vfd 253`, `fbuf 252`, `wheel 250` (fuse, the NFS server and renices after) — and mounts
the stick on `/tmp/0` (vfat `shortname=winnt,utf8=1`, then plain vfat, then NTFS `nls=utf8`). `cdmp_supervisor`
watches the driver's long-EJECT flag (40 polls of a 100 ms timer ≈ 4.1 s): `killall cdmp_next; umount -l /tmp/0`,
then a CD eject retried forever (one-shot per boot on units without a drive). The checker now does the same
udevtrigger + table in the same order before our player gets anywhere near the hardware, verifies `254 cdmp_drv` in
`/proc/devices` (else: stock, our player never runs), and leaves nothing mounted when stock starts.

### The checker, rewritten for the box's real shell (`mdj_checker.sh`)
- Runs under BusyBox 1.15 ash with only its 63 applets: no arithmetic expansion (counters are strings), no
  `[ "$a" = "(" ]` (that ash's test takes it for a parenthesis — x-prefix compares), ELF recognised with `dd`, and
  **no redirection on a special built-in** — `{ : >> "$PLOG"; } 2>/dev/null` makes a non-interactive ash *exit* when
  /tmp is full or read-only (confirmed: rc 2), so the log probe is `cat /dev/null >> "$PLOG" || PLOG=/dev/null`.
- The stick at boot: two-phase wait (up to 4 s for anything; if a USB mass-storage interface is on the bus, up to
  20 s for a mountable volume — but only **5 s once the stick's disk is in sysfs** and still nothing mounts: an exFAT
  stick or an empty card reader used to cost 20 s on every boot), own block nodes from sysfs (no wait for udevd),
  every partition of every `sd*` disk or the whole disk for a superfloppy, read-only peek.
- `MDJ_STOCK*` in the root, any case and extension, file or folder (Notepad's `mdj_stock.txt`, TextEdit's
  `MDJ_STOCK.rtf`), macOS `._` companions ignored → the stock app, no player started.
- Candidates, most preferred first: a deployed override (RAM), `MDJ/mdj_player` from the stick (copied to RAM, now
  only if ≤ 4 MiB — /tmp is ramfs, a huge file would eat the box's memory), the baked player, the stock app. An
  override or a stick player must be an ARM ELF that answers `--ping` within 5 s (a script or a foreign binary on a
  stick is never run as the player). Each is given up on after exit 43, 3 exits within
  30 s of starting, 5 abnormal exits within 10 minutes, or a stopped heartbeat (the watchdog kills a player whose
  heartbeat file has not come back for 4 × 15 s; a player that never made one — an old build — is never touched).
- **The hand-over note** (reviewer finding B4): the player writes `/tmp/mdj_handover` with its reason *before* its
  shutdown does anything that can block or crash, and the checker treats that file as a hand-over whatever the exit
  code — 42, a segfault in the cue write, or the watchdog's SIGKILL in a `sync()` stuck on a dying stick. A note
  from an earlier run is deleted before each start.
- Every background job is reaped (`kill -9` + `wait`): this ash keeps a job-table entry per background job until it
  is waited for, and the boot runs for days (B6). The two deadlines that span a whole player run — the 30 s "early
  exit" window and the 10-minute crash window — are no longer bare `sleep`s whose liveness is read with `kill -0`: a
  sleep that has ended is collected by ash during some later wait, and hours into a set its PID can belong to anything,
  so the old `kill -0` could misread the window and the kill could hit a stranger. `timer()` writes a file when the
  deadline passes and then idles (`exec sleep`) until it is reaped, so the PID the checker kills is always still its
  own; "past the deadline" is the file existing. The watchdog subshell ends the same way.
- When it falls back on a stick set up for the player (an `MDJ` folder), the reason, the checker log and the player
  log go to `MDJ/last_fallback.log`.
- `/tmp/mdj_hold` (bring-up): while it exists, a player that stops is not restarted and the stop is not counted — so
  `mdj_input_test` / `mdj_output_test` can get at `/dev/keyb` (below). RAM only: gone at the next boot.
- `MDJ_DRYRUN` (what the instrument image runs on the unit) also reports any applet the scripts need that is not on
  PATH.

### The wrapper: the stock app is reached even if the checker dies (`checker_wrapper.sh`)
The checker is the one script nothing restarts. A parse error anywhere in it (ash parses as it goes — an error in the
main loop only fires after the boot part ran), a fatal shell error, the file missing, a kill: before, any of these
left the unit with no app at all, and the stock app is where the SHIFT+USB updater lives — the soft brick. The image
now installs the checker as `/usr/bin/mdj_checker.sh` and puts a small wrapper where inittab looks: it runs the
checker, and if that ever returns it stops any player left (`killall mdj_player mdj_player.override`, then `-9`) and
runs the stock keep-alive loop itself — the stock checker's loop, verbatim but for its `==`. Tested under the real
BusyBox: a checker with a parse error, a missing checker, a checker that dies while a player is running (the player
gets SIGTERM before the stock app starts), and the normal boot (the wrapper stays out of the way). The instrument
image carries a copy and `sh -n`s it on the unit.

## Layer 2 — the player
- **`/dev/keyb` was opened twice: on the unit the player would have exited 43 on every boot (B1).** Every one of the
  five cdmp_drv devices is **single-open**: `device1_open` (`modexample.ko` .text+0xdc4) returns −EBUSY while a
  counter at `.bss+0x14` is set; `device2..5_open` do the same on their own counters; release clears it. The stock
  app opens `/dev/keyb` once, `O_RDWR` (cdmp_next 0x5e4a8), for reads, LED writes and ioctls. The player opened it
  `O_WRONLY` for LEDs/ioctls and again `O_RDONLY` for input → EBUSY → "no input device" → exit 43 → stock. Not a
  brick (the fallback worked as designed), but the player could never have run. Now: one `O_RDWR` descriptor shared
  by input, LEDs and ioctls; the exit-43 reason names the errno (and, for EBUSY, the likely holder). Nothing in the
  host tests modelled exclusivity, which is how it survived: `single_open_shim.c` (LD_PRELOAD) now gives stand-in
  files the driver's rule across processes (flock) and logs every open, refusing and logging any NAND or memory
  device; `single_open_test.sh` runs the real device path on it.
- **The hatch hands over on the release, not while held (B2).** SHIFT+EJECT held 3 s used to exit 42 at 3.0 s with
  the buttons still down; a user who kept holding past ~4.1 s triggered the driver's long-EJECT, and the supervisor
  then killed the stock app the player had just handed to. Now: "KEEP HOLDING" at 1 s, "RELEASE: STOCK FIRMWARE" at
  3 s, the hand-over when either button comes up; at 10 s without a release (a jammed button) it goes anyway. Armed
  only after both buttons were seen released, so a zero-filled or stuck record never fires it.
- **The EJECT/SHIFT polarity was wrong.** The driver's EJECT and SHIFT fields are active-low (0 = pressed: the
  driver's own long-EJECT poller and cdmp_next agree); TOUCH is already inverted by the driver. The player read SHIFT
  inverted. `mdj_input.h` now exposes `eject_down`, `shift_down`, `touched`.
- **The runtime MDJ_STOCK check sees every partition (B5).** The player tried a fixed list of udev nodes (sda1, sda,
  sdb1 …). `mdj_stick.h` walks sysfs exactly like the checker: every `sd*` disk, its partitions in order, else the
  whole disk; udev's node only when its numbers match sysfs, else its own under `/tmp/mdj_dev`; the first partition
  with a library is used, else the first that mounts; `MDJ_STOCK` on any of them hands over. Never anything but `sd*`.
- **No retry storm on a read-only stick (B6).** A pending cue write on NTFS (read-only on this kernel) or a locked
  card was retried every 1.5 s for the rest of the set — two log lines and a `sync()` each time, into a log in RAM.
  A failed remount-rw now turns cue write-back off until the stick is re-inserted ("USB READ-ONLY: CUES NOT SAVED");
  write errors back off (5 s, 15 s) and stop after three. The player's own log is capped at 1 MiB per run (the
  checker rotates between runs).
- **Failing fast and leaving cleanly.** A player that cannot open the framebuffer, `/dev/keyb` or the audio device
  exits 43 (after MDJ_DIAG has had its chance to write its report): the checker moves on at once instead of watching
  a dark unit. `app_shutdown` is the one exit path: hand-over note first, outputs muted, pending cues and settings
  written (with a fresh heartbeat between the slow steps), `sync`, the stick detached, `_exit` — no joins, so a
  thread stuck in a driver call cannot turn a hand-over into a hang. A mount left by a crashed run is detached at
  start; one that vanishes under the player (the supervisor's `umount -l /tmp/0`) is mounted again. MDJ_DIAG's flag
  is consumed *before* its 53-second run, so a crash during it cannot loop it on every restart.

## Reviewer finding A1: the shipped image was not the reviewed code
The second review extracted the shipped `mdj_player.gci` and found the checker and player of an earlier build (the
player without any of the ways back, the checker with a FAT-only exact-name hatch). Flashed as it was, three of the
four documented ways back to stock would not have existed. Both images are rebuilt from the current sources, and
three new gates make it impossible to ship that way again: `tools/gci_members.py` extracts the **last** member of
each path from a shipped image (what the kernel leaves in the rootfs) and `verify.sh` compares the player, checker,
wrapper and tools in `mdj_player.gci` and the dry-run copies and probe in `mdj_instrument.gci` with the sources; and
since the ARM cross-build is deterministic, every shipped `.armv5` that goes into an image must equal a fresh build
of the current sources byte for byte.

## Not changed, on purpose (reviewer's C-list)
- `udevtrigger` runs twice on a fallback (ours, then cdmp_next's own): stock does the same on every respawn of its
  app; the udev rules are idempotent.
- On a fallback the stick is mounted read-write for a moment to leave `MDJ/last_fallback.log` — only when an `MDJ`
  folder shows it is set up for the player, and unmounted (checked in `/proc/mounts`, lazily if needed) before stock.
- At exit the player leaves the headphone amp powered and released from ground (ext-mute re-asserted): that is the
  state every stock respawn (after its own crash or a long-EJECT kill) starts from.
- The 4 s no-stick window stays: the stick enumerates after the driver load switches the USB mux to the front.

## The harness had a blind spot too
Under `CK_BUSYBOX_ROOT`, the BusyBox applets run in qemu with `-L <extracted rootfs>`, and qemu serves any path that
exists under that prefix — including the rootfs's **empty `/proc`**. So `pidof`, `killall` and `ps` saw no
processes at all in the emulator. Nothing the checker decided depended on them (the stock loop is entered with
`MDJ_TEST_ONESHOT`), but the wrapper's whole job is `killall` + `pidof`. The emulator now gives qemu a sysroot of just
the loader, the libraries and busybox; the wrapper scenarios run in their own PID namespace, so its `killall` can
never reach the host's processes. Seeing processes had a second effect, caught by the first 240-boot soak: with four
boots side by side, one boot's stock loop asked `pidof cdmp_next`, found ANOTHER boot's stock app and waited for it
(boot 115 of seed 4242 "ended nothing"). Every soak boot now runs in its own PID namespace too, as each real box does.

## Numbers
- **Boot emulator** (`checker_test.sh`): 58 checks — stock parity, the hatch as people write it, late/slow/exFAT/
  superfloppy/NTFS/two sticks, rc 42/43, the hand-over note through a crash and through a watchdog kill, a stale note,
  crash loops, the watchdog, the override chain, a stick player over the RAM limit, a foreign major, unwritable logs,
  the bring-up hold, nothing mounted for stock, the wrapper (parse error, missing checker, death with a player
  running, normal boot), `sh -n` of both scripts, and the static rules (no arithmetic, no compound or special-built-in
  redirection, only stock applets) — all pass under the box's real BusyBox 1.15 ash, and under dash.
- **Boot soak** (`boot_soak.py`, real BusyBox, seed 4242): **240/240** randomised boots ended where the independent
  model of the policy says — 164 in the stock app, 76 with a player running (71 baked, 3 from the stick, 2 deployed
  overrides) — in 639 s, four at a time, each in its own PID namespace.
- **Player soak** (`soak_seeds.py`, the final build): **40/40** sessions — 60 simulated minutes each over 16 track
  seeds, 16 library/USB-churn seeds, 4 FLAC seeds and the ASan+UBSan track and library hours — in 975 s; every
  session's underruns, far jumps, loads and USB pulls are **identical** to the soak run before this addendum's player
  changes (the boot and robustness work did not move the audio path by a sample).
- `hatch_test`, `stick_test` (host and ARM under qemu), `single_open_test.sh`, the sim's BUTTONS legs (release → 42
  with the prompt; held 4.5 s without a release → no hand-over; never armed → none; 10 s → 42; `MDJ_STOCK` → 42), the
  device path's exit 43: all pass.
- `verify.sh`: **131 checks, 0 failures, 0 skips** (118 before this addendum). New gates: the shipped images'
  members against the sources, the shipped ARM binaries against fresh deterministic builds, the boot-ROM rules and
  `tools/imgverify` on built and shipped images, the boot emulator under the real BusyBox and under dash, a 24-boot
  real-BusyBox soak, `hatch_test` / `stick_test` on the host and as ARM binaries under qemu, the release-hatch sim
  legs, the device path's exit 43, `single_open_test.sh`, and the instrument logger running the checker's and the
  wrapper's `sh -n` under the real ash.
- Images (both rebuilt from these sources; `sbv2_pack.py --check` and `tools/imgverify` pass on both; the kernel's own
  unpacker leaves `cdmp_next_checker.sh` = the wrapper, 1553 B, 0755): `mdj_instrument.gci` `1b77bd5718c4acd8…`
  (bit-reproducible), `mdj_player.gci` `eb32ceba7e7f465e…` (carries a build timestamp; what matters is checked member
  by member) with `mdj_player.armv5` `e3e55db87ef49304…`, `mdj_checker.sh` `3f9c0817334011f6…`, `checker_wrapper.sh`
  `b018af0bf5de5459…`; 54,350 B of initramfs headroom left.

## What is still open
Nothing here has run on a unit. The two things the bench cannot settle: that the MDJ-500's EJECT button is on GPIO 21
(the panels have EJECT and SHIFT buttons — VirtualDJ's hardware manuals list both for the MDJ-600, described there as
the MDJ-500's layout with CD in place of SETTINGS, and for the MDJ-1000 — and the driver configures those lines on
every unit type; `MDJ_DIAG`'s `input.txt` confirms it in one press), and everything Addendum 41 already listed (first
audio, the panel under 2.6.31). Neither stands between the unit and the stock app: the `MDJ_STOCK` stick needs no
button and works before the player starts or while it runs, every failure mode of the player that the emulator and
the soak can produce ends in the stock app, and the stock app's updater flashing the unmodified stock 6.10 file puts
the unit back exactly as it shipped. The order of operations is unchanged: stock 6.10 first, then
`mdj_instrument.gci` (whose pre-flight runs the probe, the checker's dry run and `sh -n` of the checker and its
wrapper on the box itself), then `mdj_player.gci`.

# Addendum 43 — the best next step, analysed: to a first player boot without stranding the unit

Asked after Addendum 42: "run a full analysis on what would be the best next step" — the owner is not confident
flashing because every round has found bugs in our own work. Three independent investigations ran in parallel (the
i.MX23 boot ROM and the unit's own updater; a fresh adversarial review of the two flashes that would come next; the
MDJ-500's hardware recovery access), and every fact the conclusion rests on was re-checked against the firmware before
it was written down here.

**Short answer: don't flash the player image next.** The next step is a corrected instrumentation image (v2) that
makes the unit report what only the unit can tell us — above all whether a working second firmware copy exists — and
backs that copy up. The player image follows only once a way back that doesn't depend on our code is confirmed, and
then first as an opt-in build that boots the stock app unless a stick asks for the player.

## 1. What is established, and how
**The images are valid by four independent checks** (stock, `mdj_instrument.gci` and `mdj_player.gci` all pass all four):
our `sbv2_pack.py --check`; Rockbox's `sbtoelf` (third party); the Linux 2.6.31 kernel's own `unpack_to_rootfs()`
(vendored, run on the host); and **the unit's own updater**, `/usr/bin/kobs-ng` from the stock rootfs, run under
qemu as `kobs-ng imgverify -v -z` (its `/proc/cpuinfo` path redirected to a file saying "Freescale MX23", because qemu
fakes cpuinfo — a 12-byte patch of the path string, nothing else). The fresh review re-derived the same with its own
decryptor and found the instrument image identical to stock except rc.local plus three added files (inittab, rcS,
`cdmp_next`, `cdmp_next_checker.sh`, busybox and kobs-ng byte-identical), and the player image identical except
`cdmp_next_checker.sh` (= the wrapper) plus the added files; the kernel bytes are identical in both.

**How the stock updater actually works** (disassembly of `cdmp_next`, `kobs-ng`, `modexample.ko`):
1. It lists only files whose name contains `cdmpnext_update` and `.gci` (`ls "%s"|grep cdmpnext_update|grep .gci`)
   and runs `kobs-ng update -v -0 -d <file>` through a shell — a name with spaces or "(1)" breaks the command.
2. Around that command (cdmp_next 0x7d03c–0x7d058) it calls ioctl 0x4004FB00 with 1, then 0 after a 1.5 s wait. The
   driver writes bit 1 of HW_RTC_PERSISTENT1 (SET 0x...74 / CLR 0x...78; it logs "!!! recovery mode asserted"). In the
   ROM's terms that bit is **NAND_SECONDARY_BOOT** (IMX23RM Rev.1 p.35-5): while it is set, a reset boots the second
   firmware copy. So Gemini's own flasher protects its write window against a crash — provided copy #1 is a working
   firmware. (HARDWARE-ABI.md and `mdj_output.h` called FB00 "recovery mode": corrected.)
3. `kobs-ng update` calls `bootstream_verify` (0x97a0) **before** `mtd_open` (0x97bc); a failure prints "ERROR:
   bootstream '%s' is invalid" and exits through `usage()` without touching the flash. Run against deliberately broken
   copies of `mdj_player.gci`, the unit's kobs-ng **rejected** a plain-sum command checksum ("boot cmd checksum failed")
   and a stale file-SHA-1 trailer — together exactly what our packer produced before Addendum 42 — and **accepted** a
   wrong LOAD CRC and a flipped data byte (with a consistent trailer): it does not check LOAD CRCs; only the ROM does,
   and for those our check and Rockbox's stand in. **Correction to Addendum 42:** the packer bug was real, but the
   updater would have refused that image with an error and left the unit on its old firmware — not a likely hard brick.
4. It then writes firmware copy #0 and rewrites the LDLB (UPDATE_BS0|UPDATE_LDLB = 0x0A, kobs-ng 0x987c; for a
   same-size image the LDLB content is unchanged). The NCB, the DBBT and **copy #1 are never written by an update**.
   There is no read-back check, and a stick pulled mid-write is read as zeros.
5. The flasher ignores kobs-ng's exit status: the screen says "Update OK" whatever happened, then "Please Power Off",
   and loops — nothing reboots. "Update OK" proves nothing.
6. Hazard for anything that ever calls kobs-ng on the unit: `main` (0xa1c4) hands every first argument it does not
   recognise to `init_main` with the full argv — `init` installs all boot structures and both copies. Nothing we ship
   calls kobs-ng; anything that does must spell `dump` / `extract` / `imgverify` exactly, asserted by a test.

**What the boot ROM does** (IMX23RM Rev.1 ch. 35): a read error in the primary firmware → it sets NAND_SECONDARY_BOOT,
resets and boots copy #1 (p.35-20, Fig. 35-8); no NCB/LDLB or nothing bootable → **USB recovery mode** (35.9.4),
unless the DISABLE_RECOVERY_MODE fuse is blown; FORCE_RECOVERY (PERSISTENT1 bit 0) enters recovery on demand and the
ROM clears it. Not documented: whether a content error (bad checksum/CRC) in copy #0 also falls back to copy #1. And an
image that loads cleanly and then misbehaves in Linux gets no ROM fallback at all.

**Recovery access on the MDJ-500** (firmware + public sources; no teardown or service manual exists publicly):
- the stock app's updater from the front panel and a stick — needs the stock app to run;
- copy #1 — never touched by updates, contents unknown (factory firmware, most likely);
- USB recovery — the SoC's single USB port goes through a switch on GPIO 27 (front stick socket / rear PC socket; the
  MDJ-500/600 polarity is inverted against the 900/1000, `usb_mux_set`). Its position at reset, while the ROM runs, is
  set by the board: unknown. Only the rear USB-B is a safe place for a PC (the front socket is a host port);
- a root shell on the serial console: the bootlet's command line is `console=ttySP1,115200` (AUART1) and inittab
  respawns `-/bin/sh` there — inside the case, with a 3.3 V USB-serial adapter; pads undocumented;
- the rear power rocker is (very likely) a hard switch, so "hold the power button for recovery" (PSWITCH) is out of
  reach from outside.
Gemini publishes one "MDJ Series 6.10 Update" for the line (downloads page) and documents no downgrade rule; the 6.10
updater has no version check.

## 2. What can go wrong, step by step
| Step | What can go wrong | How likely | Result | Way back |
|---|---|---|---|---|
| any flash, stock included | power lost or stick pulled during "Updating…" | low with stable power and hands off | copy #0 partial (a crash with the vendor's flag set boots copy #1) | copy #1, else USB recovery |
| stock 6.10 | nothing beyond that window | — | — | — |
| instrumentation, current v1 | evidence lost: `cdmp_next` creates `/tmp/0` and `/tmp/1` in RAM at start (mkdir at 0x12a58/0x12a64) and the logger takes any writable `/tmp/N` for a stick, so the once-per-boot pre-flight can be spent writing into RAM | likely, timing-dependent | the main purpose fails silently | none needed |
| instrumentation, current v1 | writes ~14 files + `sync` to every stick every 15 s; the probe touches 12 MiB while the stock app starts (its .bss alone is ~24 MiB on a ~60 MiB box) | possible | a FAT damaged if pulled mid-burst; an OOM kill of the stock app (restarted by the stock checker) | none needed |
| player image | the wrapper/checker behave differently on the real kernel than in the emulator | low (real BusyBox, 240-boot soak, on-unit dry run first) | boots, never reaches the stock app: soft brick | the MDJ_STOCK stick (same code), else the serial shell (open the case) |

Nothing in the instrument image can block the stock boot (rcS runs rc.local as a child; the logger is one
backgrounded block; the whole rc.local passes the box's own `sh -n`). Its defects cost evidence, not the unit.

## 3. The options
- **A. Flash the player image now** — no: its one remaining failure class (soft brick) has, today, only our own code
  or opening the case as a way back.
- **B. More desk review** — two independent reviews found no brick path in either image; what is still unknown lives
  on the unit. Diminishing returns.
- **C. Stock 6.10 first** — worth it only if the unit is not on 6.10: the "Current version" changes, proving the
  update path with vendor bits only. On 6.10 already, it is one more write window for no visible information.
- **D. Instrumentation v1 as built** — safe, but its evidence can land in RAM. Not worth a flash.
- **E. Instrumentation v2** — recommended; §5.
- **F. Open the case first, fit a serial header** — the strongest net against a soft brick and the best tool for the
  first player boot; costs disassembly and probing for undocumented pads. Optional, becomes required if E finds no
  other way back.
- **G. Active recovery tests** — after E: reboot once into copy #1 on purpose (PERSISTENT1 bit 1, then clear it), and
  enter USB recovery on purpose (bit 0, cleared by the ROM) with a PC on the rear socket. Each writes one documented ROM
  bit and reboots; together they turn the two biggest unknowns into facts without opening the case. Only after E shows
  copy #1 valid and recovery not fused off.
- **H. Opt-in player image for the first flash** — the checker boots the stock app unless a stick at power-on carries
  `MDJ_PLAYER`. With no stick the unit is a stock unit; pulling the stick and power-cycling always gets back. Shrinks
  the soft-brick surface to the checker's first seconds, which the v2 dry run will have exercised on the unit.

## 4. Recommendation, with gates
0. On the PC: Gemini's download must hash to `d0983e3f…ab630`.
1. On the unit: SHIFT+USB shows "Current version". Older → flash stock 6.10 and confirm it now says 6.10; 6.10 →
   skip; newer → stop. (Only with a stick holding an update file in: without one SHIFT+USB shows nothing. Addendum
   58 §18.)
2. Flash instrumentation v2; boot with a scratch FAT32 stick carrying an `MDJ_DEBUG` folder; send the folder back.
3. **Gate:** copy #1 extracted and verified as a valid stream (on the unit and on the PC with all four checks);
   recovery not disabled by fuse; no unexpected bad blocks in the boot area; memory headroom measured with the stock
   app running; probe and dry run clean.
4. G (or F) — recommended before the player, required if 3 shows no working copy #1.
5. Flash the opt-in player image (H); first boot with the `MDJ_PLAYER` stick; anything wrong → pull it, power-cycle.
Every flash: §0 of BRINGUP.md — exact file name, stable power, hands off during "Updating…", power off at "Please
Power Off".

## 5. Instrumentation v2 — the changes (the background logger only; the boot path stays byte-identical to stock)
- acts only on a stick that `/proc/mounts` lists and that carries an `MDJ_DEBUG` folder; once per boot; writes
  nowhere else;
- the probe allocates 2 MiB, not 12;
- adds: `free`, `/proc/meminfo` and the stock app's VmRSS/VmSize; `/proc/mtd`; `kobs-ng dump -v`; `kobs-ng extract -0`
  and `-1` onto the stick (read-only paths per the disassembly; each needs about the image size in RAM for a temp
  file, so only when MemFree allows); read-only register reads with the stock `regutil ADDR` (one argument = read):
  RTC PERSISTENT1, the unit-type strap, OCOTP ROM0–2 (recovery-disable and boot-mode fuses), HW_POWER_STS;
- tests: every kobs-ng / regutil command line asserted exactly; the logger run under the real BusyBox with empty
  `/tmp/0` and `/tmp/1` present — the case v1's test missed.

## 6. What would change this
Copy #1 missing or invalid, or recovery fused off → the serial header (F) becomes a prerequisite for any player image.
A unit not on 6.10, or a dry run that decides differently on the real kernel → fix and re-run before going on.

Sources: [IMX23RM Rev. 1](https://www.nxp.com/docs/en/reference-manual/IMX23RM.pdf) ch. 35 (persistent bits p.35-5,
boot image recovery p.35-20, recovery mode 35.9); [nxp-imx/imx-kobs](https://github.com/nxp-imx/imx-kobs) (`main.c`,
`mtd.c`, `mtd.h` UPDATE_* flags); [Rockbox sbloader](https://github.com/Rockbox/rockbox/blob/master/utils/imxtools/sbtools/sbloader.c);
[barebox imx-usb-loader](https://github.com/barebox/barebox/blob/master/scripts/imx/imx-usb-loader.c);
[Gemini downloads](https://geminisound.com/pages/downloads); [Gemini MDJ-500](https://geminisound.com/products/mdj-500).

# Addendum 44 — instrumentation v2: the logger rebuilt, the image built and checked four ways, two review rounds

The ask: "continue work on the mentioned bugs", meaning the three v1-logger defects of Addendum 43 §2/§5. The result is
`mdj_instrument_v2.gci` (sha256 `d99cfa89ffc13578b94b2724a81bab2d77d168609169246887d921f2b589c6a8`, 11,672,096 B, the
stock size). It is stock 6.10 plus the same four initramfs members as v1, with only `/etc/rc.d/rc.local` changed. Kernel,
bootlets, `cdmp_next`, inittab, rcS and BusyBox are byte-identical to stock. The boot path is unchanged: the logger is a
backgrounded child of rc.local, as in v1.

## 1. The v1 defects, re-checked on the shipped v1 (sha256 `1b77bd57…`)
- **RAM taken for a stick.** v1's loop is `for M in /tmp/0 /tmp/1 /tmp/2 /tmp/3; [ -d "$M" ] && ( : > "$M/.mdjw" )`.
  `cdmp_next` makes /tmp/0 and /tmp/1 at start (Addendum 43), so the first pass after that writes the report, and spends
  the once-per-boot pre-flight, into RAM. Confirmed.
- **Writes forever.** Every 15 s it rewrote about 14 files, created and deleted `.mdjw` in the stick root, and ran `sync`,
  on every writable /tmp/N, for the whole uptime. New finding: on 2.6.31 every `sync` also makes a mounted UBIFS commit,
  even with nothing to commit. So while the stock app had its settings volume mounted, v1 caused a NAND write on mtd1
  every 15 s. A second new finding: rcS runs `rc.local stop` at shutdown and v1 never checked `$1`, so a shutdown started
  a second loop.
- **"The probe touches 12 MiB": corrected.** The shipped `mdj_probe` never allocates it. clang removed the
  malloc/memset/free pair (allocation elision), and the OK flag is a constant 1 stored to a volatile byte (code
  @0x21920–0x21944). So `PROBE malloc_12mb OK allocated and touched 12 MB` is printed unconditionally. Under
  `qemu-arm -strace`, the probe's only memory syscalls are an 8 MiB thread-stack reservation (PROT_NONE then mprotect;
  only touched pages count) and the 64 KiB mmap test. The probe was therefore never an OOM risk, but that test is a false
  positive.
  - v2 keeps the probe binary byte-identical (sha256 `0a52ad0d…`). Its job is to test the player toolchain's own output, so
    a rebuild with another compiler would test something else. The logger appends a NOTE to `probe.txt`.
  - The fix belongs in `mdj_probe.c`, at 2 MiB as planned: `unsigned char *volatile p = malloc(n);`. The volatile
    pointer makes the allocation escape, so it cannot be elided. Then touch one byte per 4 KiB page, read the pages back
    into a sum, and compare it with the expected value before `free`. (It went in with Addendum 58 §18's second round,
    as `malloc_2mb`, and the logger's NOTE went out.)

## 2. What v2's logger does (`v2/mdj_logger_v2.sh`, appended to the stock rc.local)
- **Start.** It runs only for `rc.local start`, or no argument; `stop` does nothing. It is backgrounded with
  stdin/stdout/stderr on /dev/null, and `rc.local start` returns in 0.08 s. Then it only **reads** `/proc/mounts`,
  every 3 s.
- **A stick qualifies only from a /proc/mounts entry.** That means a `/dev/sd*` device, mounted `rw`, with
  `MDJ_DEBUG` in its root. A plain directory such as /tmp/0 never qualifies.
- **One report per boot.** It goes into a new folder `MDJ_DEBUG/<n>/` (n = 1..30, created with mkdir, so earlier
  reports are kept), and then the job ends.
- **Pulled or swapped stick.** It writes `report.id` first and re-checks it before every step. If the stick is pulled
  or swapped, the job ends instead of writing into another stick's folder.
- **Given-up sticks.** A stick it could not use (full, 30 reports) is left alone only while it stays mounted.

Steps (in `report.txt`, each with its uptime; most important first):
| # | what | file(s) |
|---|---|---|
| 1 | system info: dmesg, syslog (+rotations), version, cmdline, cpu/mem/irq, mounts, partitions+devices, /proc/mtd + mtd sysfs, modules, ps, /dev, usb, asound, sound nodes, net, vm | `*.txt` |
| 2 | 13 registers, read-only (below) | `regs.txt` |
| 3 | `kobs-ng dump -v`: NCB/LDLB/DBBT, where both firmware copies are, bad blocks | `kobs_dump.txt` |
| 4 | (15 s later) `free`, /proc/meminfo, the stock app's /proc/PID/status and smaps | `mem.txt`, `smaps_cdmp_next_<pid>.txt` |
| 5 | probe, `sh -n` of the player image's checker and wrapper, the checker's dry run (as v1) | `probe.txt`, `checker_*.txt` |
| 6 | `kobs-ng extract -v -1` (copy #1: the question) | `fw_copy1.sb/.txt` |
| 7 | `kobs-ng extract -v -0` (copy #0) | `fw_copy0.sb/.txt` |
| 8 | `cat /dev/mtd0`: the whole boot partition, streamed (50 MiB; the first unit's is 100 MiB: Addendum 58 §18) | `mtd0_boot.bin/.txt` |
| 9 | memory again, dmesg again (kernel messages our reads caused), `DONE.txt` last | |
`md5.txt` has the unit's md5 of each image, for checking the stick transfer.

Gates:
- **NAND steps (3, 6, 7, 8).** Before step 3 the job waits up to 60 s, once, for any running `kobs-ng` (the stock
  updater) to finish. If one is still running, every NAND step is skipped. Each later NAND step re-checks.
- **Extracts (6, 7).** Each needs 64 MiB free on the stick. It also needs MemFree ≥ 20 MiB, measured after
  `echo 1 > /proc/sys/vm/drop_caches`: `kobs-ng extract` keeps an ~11.4 MiB copy of the stream in /tmp (ramfs, i.e. RAM)
  while it truncates its output.
  - This was the review's should-fix (§4). Writing the 50 MiB step 8 first filled the page cache and drove MemFree to
    1–2 MiB, so the extracts never ran. (On the bench, with a 50 MiB mtd0. No boot-partition read has run on a unit
    yet, and the first unit's mtd0 is 100 MiB: Addendum 58 §18.)
  - In 2.6.31, `drop_caches` invalidates only clean, unmapped page-cache pages. ramfs pages are always dirty, so the
    rootfs and /tmp survive.
  - Nothing persistent changes. It is the job's one write outside the stick.
- **Boot-partition read (8).** It runs only if /proc/mtd says mtd0 < 64 MiB and the stick has 256 MiB free. (This
  guard refused the first unit's 100 MiB mtd0; since Addendum 58 §18 it is mtd0 < 128 MiB.)
- **Syncs.** At most six. Every `sync` on this kernel commits a mounted UBIFS, so v2 adds about six small commits per
  boot where v1 added one every 15 s.

Register reads go through `rr NAME ADDR` → `/usr/bin/regutil "$2"`, i.e. exactly one argument. regutil main @0x865c:
- argc 2 → one 32-bit load through an `mmap` of /dev/mem, then printf.
- argc 3 → a write.
- argc > 3 → nothing.
- The address parser (@0x8544) takes hex without `0x`, upper- or lower-case.

All 13 addresses come from Rockbox's imx233 register headers:

| registers | addresses |
|---|---|
| RTC_STAT and RTC_PERSISTENT0–5 | 0x8005C010, 060, 070, 080, 090, 0A0, 0B0 |
| OCOTP_ROM0–2, OCOTP_VERSION | 0x8002C1A0, 1B0, 1C0, 220 |
| POWER_STS | 0x800440C0 |
| DIGCTL_CHIPID | 0x8001C310 |

New facts from this work:
- **Unit type.** It is not a GPIO strap. It lives in **HW_RTC_PERSISTENT3 bits 0–4**: modexample's `unit_type_get`
  is `*(0xF005C000+0x90) & 31`. It is set before Linux runs.
- **Boot partition size.** The vendor kernel sets the NAND boot area, mtd0, to **50 MiB**: `0x03200000` in the gpmi-nfc
  platform data at VA `0xc0abf5a4`, found by the reviewer and confirmed here. That is room for two 11.4 MB copies.
  (Wrong: the value is right, but it is one boot area per NAND chip, and on a one-chip NAND the kernel doubles it. The
  first unit's mtd0 is 100 MiB: Addendum 58 §18.)

## 3. kobs-ng `dump` and `extract` are read-only on NAND (disassembly of the stock binary, unstripped)
- **`main` @0xa1b8** compares argv[1] with exactly `dump`, `extract`, `init`, `update` and `imgverify`. Anything else
  goes to `init_main(argc, argv)`. So the logger spells all three calls literally, and two rule checks enforce it.
- **Call graph.** Nothing reachable from `dump_main` or `extract_main` reaches `mtd_write*`, `mtd_erase*`,
  `mtd_markbad`, `mtd_commit_bcb`, `*_commit_structures`, `init_main` or `update_main`.
- **ioctls.** These paths can issue:
  - `MTDFILEMODE`, which applies per open file;
  - `MEMGETOOBSEL`, `MEMGETINFO` and `MEMGETBADBLOCK` (reads);
  - `MEMSETOOBSEL` (0x40c84d09, in `mtd_set_ecc_mode` and `mtd_close`). The kernel's own `mtd_ioctl` switch
    (@0xc092127c) has no case for it and returns `-ENOTTY` (@0xc09212fc), so it does nothing.
- **Files and devices.**
  - `/dev/mtd0` is opened O_RDWR but never written.
  - The DCP device-node path (mknod in /tmp) is reached only with `-d`.
  - `.kobs` is read from the cwd, so the logger runs it from `/`, where there is no `/.kobs`.
  - `discover_boot_rom_version` needs "Hardware : Freescale MX23" in /proc/cpuinfo.
- **extract.** It reads copy N page by page and skips bad blocks, as the ROM does. Then it runs `bootstream_verify`
  with the zero key, copies the stream into `tmpfile()` (/tmp), and rewrites the output truncated to the stream length.
- **dump.** `Firmware: image #N @ 0x… size 0x… - available 0x…` gives byte offsets in mtd0 (LDLB sector × 2048).
- **Independent confirmation.** The reviewer reached the same conclusions independently.

## 4. How it was built and checked
- **Build pipeline.** The project's `sbv2_pack.py` and `build_instrument_fw.py` were not in this workspace, so the
  pipeline was rebuilt from the format (`tools/sb2.py`, `newc.py`, `build_gci.py`, following Rockbox `sb.c`):
  1. decrypt;
  2. take the stock cpio up to its TRAILER, append our members, then add the stock TRAILER and padding;
  3. zopfli, 15 iterations, gzip FLG 0;
  4. zero-pad to the 7,342,846 B cap;
  5. fix the LOAD CRC, then its checksum;
  6. re-encrypt;
  7. fix the trailer.
- **It reproduces the shipped v1 byte for byte** (`build_gci.py --selftest-v1` → sha256 `1b77bd57…`), so it is the
  same transformation as the project's builder.
- **`tools/verify_image.py`: 12/12 on v2.**
  1. our rules;
  2. Rockbox `sbtoelf`, built from source: header SHA-1 Ok, key slot 1 Match, 82/82 LOAD CRCs Ok, file SHA-1 Ok;
  3. the unit's own `kobs-ng imgverify` under qemu: "is a valid bootstream";
  4. the 2.6.31 `unpack_to_rootfs` + `gunzip`, vendored (`tools/kunpack/kunpack.c`).

  Plus: kernel bytes outside the initramfs region identical to stock; every other command identical; the first 0xC0
  bytes (header, section table, keys, TAG) identical; the unpacked tree equal to stock's except exactly the four
  members, each byte-identical to its source.
- **Logger, `v2/test/test_logger_v2.sh`: 44 checks.** The stock rootfs runs in a chroot, with the box's own BusyBox
  1.15 ash under qemu + binfmt and `rc.local start` called as rcS calls it. /proc, /sys and /dev/mtd0 are fake.
  kobs-ng and regutil are stubs that record their exact argv and cwd. Scenarios:
  - **No write anywhere:** the v1 trap (/tmp/0 and /tmp/1 as RAM dirs, with or without `MDJ_DEBUG` in them), no
    folder, read-only NTFS, a non-sd device, tmpfs, and `rc.local stop`;
  - **the full report** with a 50 MiB mtd0 (the test now: Addendum 58 §18). Whole-root snapshot: nothing outside
    `MDJ_DEBUG/1` except "1" in drop_caches. Exact argv and order. `mtd0_boot.bin` byte-identical. `DONE.txt` last.
  - **the next boot** (folder 2, folder 1 untouched);
  - **a pulled stick:** the job ends and nothing is written into the RAM /tmp/0;
  - **a swapped stick:** the other stick's folder is untouched;
  - **the stock updater running:** every NAND step skipped;
  - **a given-up stick replaced** on the same mount point;
  - **a late stick, low RAM, mtd0 ≥ 64 MiB, a small stick.** (The test now: Addendum 58 §18.)
- **Static rules (`static_rules.py`)** check: no `$(( ))`; no redirection on a special built-in; stock applets only;
  regutil only via `rr` with one literal allowlisted address; kobs-ng only as the three allowed lines; mtd0 only read;
  every write redirection targets `"$D/…"`, /dev/null, or drop_caches once. Twelve deliberate mutations are each caught
  by their own rule.
- **Shipped equals tested.** The harness was also run on the members unpacked from the built image, not just the
  sources.
- **Independent adversarial review, two rounds**, on a copy: its own decryptor, the kernel's own inflate, the
  disassembly, and real-mount pull/swap/busy-umount runs. Round 1 had no blockers and one should-fix (the RAM gate),
  now fixed. Round 2: no blockers, should-fix resolved. Notes kept as operating rules (§6):
  - An EJECT pressed during a long step finds the stick busy, and cdmp_next then reloads the USB stack ("mount err,
    DEVICE IS BUSY, RELOAD ehci_hcd"): the report is cut short and the FAT may be left dirty.
  - `report.id` is checked per step, not per write.
  - `mtd0_boot.bin` is the ECC-corrected data, with no OOB and bad blocks in place. The NCB/LDLB/DBBT pages read
    garbled there; read them from `kobs_dump.txt`.
- **What the bench cannot settle.**
  - MemFree after the drop with the stock app idle. The reviewer estimates 26–31 MiB from `cdmp_next`'s .bss use:
    main clears 2.66 MiB, and the 6.96 MiB stream buffer is touched only while a track streams. If it is lower, steps
    6–7 log the reason, and copy #1 is cut out of `mtd0_boot.bin` on the PC instead. (The first unit had 18,564 kB with
    the stock app running, so steps 6–7 were skipped, and the 64 MiB guard refused its 100 MiB mtd0, so there was no
    `mtd0_boot.bin` either: Addendum 58 §18.)
  - The FAT case-insensitive lookup of `MDJ_DEBUG`: this sandbox's kernel has no vfat.

## 5. Reading the report: `tools/mdj_report_check.py MDJ_DEBUG/<n> --stock cdmpnext_update_6.10.gci`
- **Unit.** The unit type from PERSISTENT3, cross-checked with the driver's dmesg line.
- **Boot bits.** PERSISTENT1's FORCE_RECOVERY and NAND_SECONDARY_BOOT; any set bit is an ALERT.
- **Fuses.** The raw OCOTP ROM0–2. Decode them against IMX23RM ch. 35 "OTP eFuse": no public header defines those bits.
  (Since Addendum 48 the checker decodes them; Freescale's i.MX23 Linux header does name the ROM0 fields, but not the
  recovery bit.)
- **Boot structures and bad blocks.**
- **Both copies, two ways:** the `kobs-ng extract` files, and cut out of `mtd0_boot.bin` at the LDLB offsets, skipping
  listed bad blocks as the ROM does. Each is checked against the ROM's rules, with its header timestamp, its version
  string (from its own `cdmp_next`), and whether it equals the stock 6.10 file.
- **The rest:** md5 transfer checks, memory, probe and dry-run status, and new kernel messages.
- **The output.** It ends with the Addendum 43 §4.3 gate, item by item. It was tested on a synthetic report: copy #1
  placed across a bad block was recovered byte for byte, and a missing copy #1 gives G1 FAIL.

## 6. Operating it (BRINGUP §2/§3)
1. Rename `mdj_instrument_v2.gci` to `cdmpnext_update_6.10.gci` on a FAT32 stick and flash it by the rules of BRINGUP §0.
2. Prepare the report stick: an **empty FAT32 stick** with a folder named exactly `MDJ_DEBUG` in its root.
3. Insert the report stick, then power on.
4. If the stock app asks "Perform indexing now?", answer **No**.
5. Don't press EJECT or USB, don't pull or swap the stick, and don't load tracks. **Wait 10 minutes**: the report takes
   about 1–3 minutes (about 2–4 since Addendum 58 §18), and nothing on the screen shows it.
6. Power off, then read `MDJ_DEBUG/1/` on the PC. `DONE.txt` must be there; if it isn't, the report was cut short, so
   power on again (the next report goes to `MDJ_DEBUG/2/`).
7. Run the checker and send the folder: about 75 MB with `mtd0_boot.bin`. (About 105 MB with the first unit's 100 MiB
   `mtd0_boot.bin`, about 130 MB with both extracts as well: Addendum 58 §18.)

# Addendum 45 — the project restructured, rebuilt and re-verified from scratch; the no-brick rules made a checked contract

The ask: "These are all files. Maybe we can do everything again and clean stuff out?". It followed "rework them …
keep it all structured … both soft and hardbricking are not allowed". The inputs were the two zips: `mdj900-re.zip`
(the project tree) and `mdj900-your-uploads.zip` (the stock 6.10 file, the rekordbox export, three superseded files).
The work came in five parts:
1. verify the tree as uploaded;
2. restructure it, with no change to anything that runs on the unit;
3. add the checks the no-brick rules were missing, and write the rules down as `docs/SAFETY.md`;
4. independent reviews, and the fixes they asked for (§5);
5. rebuild and re-verify everything from the new tree (§7).

## 1. The tree as uploaded, checked first
- **`verify.sh` unmodified on the uploaded tree: 109 passed, 0 failed** (`logs/verify_original_tree.txt`).
  - Inputs: the stock image, `export.pdb`, [track A's title]'s `ANLZ0000.EXT/.DAT`, the stock rc.local, and the extracted stock
    rootfs as `CK_BUSYBOX_ROOT`.
  - Skipped: the real-file legs (`MDJ_REAL`), because the three MP3s, their `.2EX` files, the artwork and the stick
    layout are not in either zip.
- **The toolchain was pinned from the shipped binaries.** Their `.comment` reads clang/LLD 22.1.8, which is zig
  0.17.0. With it, every one of the five ARM binaries that go into images rebuilds byte-identical to the uploaded
  ones, from the old layout and from the new one:
  - `mdj_player` `e3e55db87ef49304…`;
  - `mdj_probe` `0a52ad0d4338791a…`;
  - `mdj_netd` `70e8357c3a138489…`;
  - `mdj_input_test` `1739ad4fe4c285e4…`;
  - `mdj_output_test` `1833e2fa7366e5f2…`.

## 2. The new layout
| was | is now |
|---|---|
| `BRINGUP.md`, `FINDINGS.md`, `HARDWARE-ABI.md` | `docs/` (with `SAFETY.md` and `RELEASES.md`, new) |
| `sbv2_pack.py`, `initramfs_rebuild.py`, `build_instrument_fw.py`, `build_player_fw.py`, `tools/gci_members.py`, `tools/imgverify/` | `firmware/` |
| Addendum 44's `v2/mdj_logger_v2.sh`, `v2/test/` | `firmware/instrument/` (`mdj_logger.sh`, `test_logger.sh`, `static_rules.py`, `stubs/`) |
| `player/*.h`, `mdj_player.c`, `atomics.c`, `dr_flac.h`, `mp3/`, `LICENSE.spleen` | `player/src/` |
| `player/mdj_checker.sh`, `checker_wrapper.sh` | `player/boot/` |
| `player/mdj_netd.c`, `mdj_probe.c`, `mdj_input_test.c`, `mdj_output_test.c` | `player/onbox/` |
| every `player/*_test.c`, fuzzer, harness, soak runner, `testdata/`; `native/anlz_read.c`, `native/pdb_read.py` | `player/tests/` |
| `player/cpu_bench.c`, `player/tools/tbcount.c`, `armcount.sh` | `player/bench/` |
| `player/mkfonts.py`, `mksinc.py` | `player/gen/` |
| `player/tools/mdj_net.py`, Addendum 44's `tools/mdj_report_check.py` | `tools/` |
| `sbv2_unpack.py`, `sb_bootstream.py`, `triage.sh`, `setup-re.sh`, `artifacts/*.txt` | `re/` (not needed to build) |
| `player/*.png`, `player/screens/`, `player/soak_report/` | `docs/images/`, `docs/reports/` |

The moves change no on-box binary: the five above stay byte-identical. The scripts and tests were repointed;
`player/README.md` was regrouped by folder.

## 3. Removed, and why
All of it is still in `mdj900-re.zip`.
- **Build outputs and renders:** every `*.armv5` (`verify.sh` rebuilds them deterministically), the PPM renders, the
  `mdj_screens.zip` duplicate, a stale `verify_latest.log`, and a stray file named `\nnew=` (the captured error output
  of a broken shell command in an earlier session).
- **Images:**
  - `mdj_instrument.gci` (v1): withdrawn, Addendum 43 §2.
  - `mdj_player.gci`: never to be flashed, Addendum 43 §3 A.

  Images are build outputs now, and the ones that may be flashed are listed by hash in `docs/RELEASES.md`.
- **`artifacts/cdmp_next`:** Gemini's own 3.9 MB binary. `firmware/extract_rootfs.sh` takes it out of the stock image
  on demand.
- **The stock-firmware route of Addenda 4–10:** `native/rb2gemini.c`, `native/mp3_align.c` (+ `dr_mp3.h`),
  `native/mkanlz.py`, `native/atomics.c` (an older copy), the example sidecars, and the root `cross_xml.py` and
  `rb_source.py`. That route fed rekordbox data to the stock app through `.cross.xml`, and the replacement player
  superseded it. `anlz_read.c` and `pdb_read.py` stay as the tests' independent parsers.
- **Against the owner's design rules:**
  - `player/hello_deck.c`, the Addendum 12 milestone, which loads the whole FLAC into RAM;
  - `player/optional/` (the parked on-box waveform analyser), with its `MDJ_WAVE_HIRES` hooks in `mdj_wave.h`. Without
    the hooks the default build is byte-identical (`mdj_player.armv5` still `e3e55db8…`, `ui_test` renders
    identical).
- **The v1 logger and its test:** the logger text inside `build_instrument_fw.py` and `instrument_logger_test.py`.
- **Addendum 44's duplicate tooling:** `tools/sb2.py`, `newc.py`, `build_gci.py`, `verify_image.py`, `kunpack/`. The
  project's own pipeline now produces the identical v2 file (§4), and what those tools added that the project lacked
  moved into `firmware/` as standing checks.
- **Every other way to write an image:** the legacy `rebuild()`/`--demo` path of `initramfs_rebuild.py` and
  `sbv2_pack.py --section -o`. Neither had the stock, gzip-flag, round-trip or A5 checks (first round, §5).

## 4. One build path, and the checks it gained
This section describes the final state, after every review round (§5 says which finding led to what).
- **`initramfs_rebuild.append_and_pack`** is the one path both builders take; it was duplicated in each. It:
  - refuses any input but Gemini's stock 6.10 file (sha256), in the function itself;
  - appends only plain regular files (no link, device, directory or setuid bit), under plain paths whose parents are
    directories in the stock rootfs, and a stock path only where stock has a regular file. So the last member of
    each path is exactly what the kernel leaves, with no link or directory semantics to model;
  - appends them before the stock `TRAILER!!!`;
  - checks the gzip flags, the cap and a round trip;
  - fixes the LOAD's CRC and then its checksum;
  - re-packs through `sbv2_pack.pack`, which refuses an image that breaks a ROM rule.
- **`initramfs_rebuild.verify`**, run on every image built:
  - refuses a reference that isn't the stock file, and the stock file compared with itself;
  - compares every file byte outside the encrypted section with stock, then the decrypted section byte by byte: only
    the initramfs region and the kernel LOAD's checksum and CRC fields may differ;
  - every boot-ROM rule;
  - a gzip header with flags 0, and zeros after the gzip up to the cap;
  - a cpio that is stock's records byte for byte, then exactly the expected members, then stock's `TRAILER!!!` and
    padding; the members re-checked against what `append_and_pack` allows (plain regular files under stock
    directories, replacing only stock regular files);
  - a file it can't parse or decrypt is a failure, not a crash.
- **Both builders** write through `initramfs_rebuild.write_verified`: `OUT.partial` is created new (never over an
  existing file), verified, each last member compared with its source and mode, and only then renamed to `OUT`. On
  any failure nothing is left behind. Before building, `output_guard` refuses the stock file as the output (by any
  name or link), an output that exists and isn't a regular file, names the unit's updater lists
  (`cdmpnext_update*`, any case: the copy on the stick gets that name, never a file on the PC), and a `.partial`
  someone left.
- **`build_instrument_fw.py`:**
  - takes the stock rc.local from the image itself and appends `firmware/instrument/mdj_logger.sh`;
  - refuses to build if that rc.local breaks `static_rules.py`;
  - **rebuilds `mdj_instrument_v2.gci` byte for byte (`d99cfa89…`)** with the probe cross-built from
    `player/onbox/mdj_probe.c`. `verify.sh` requires that hash, and a CLEARED row for it in `docs/RELEASES.md`, on
    every run.
- **`build_player_fw.py`** runs only with `--test-only`. Its build id holds member hashes instead of a timestamp, so
  the test image is reproducible, and `verify.sh` prints its sha256. Its content checks raise errors instead of
  `assert`s, which `python3 -O` would drop.
- **`gci_members.py`** reads the cpio the way the 2.6.31 kernel does: on past a `TRAILER!!!`, over NUL padding, `./x`
  as `x`, junk as an error. It gained two modes:
  - `--changed-vs STOCK`: compared with stock, exactly the image's own members differ and nothing is removed
    (SAFETY A5);
  - `--extract`: the logger test runs on the members taken out of the built image, i.e. on what ships.
- **`brick_audit.py`** (new) checks SAFETY C1–C5 and D1 on the text of everything that runs on the unit:
  - R1, no NAND or memory device: by path, by name in a C string (adjacent literals joined) or shell word, as a
    filesystem type, by device number, or under the stock app's settings UBIFS (`/mnt/settings` is mtd1);
  - R2, no flash, NAND or UBI tool: every one the stock rootfs ships (`--stockroot` checks the list against it, 41
    tools), `mtd_debug`, and Gemini's `/create_ubi.sh`, which erases mtd1 because its mount always fails;
  - R3, no `kobs-ng` or `regutil` outside the logger, and not Gemini's `u` (`kobs-ng -d -v FILE`: init_main);
  - R4, no reboot, poweroff or halt (by name or path, in shell or in a C string, the syscall), no signal to init or
    to everything (`kill [-s SIG] 1`, `killall`/`pkill` of init, `killall5`), no sysrq;
  - R5, no number in the keyb driver's range in hex or decimal, no `_IO*()` macro, no computed `MDJ_IOCTL_` number,
    no ioctl through `syscall()`, and every `ioctl()` outside the two keyb wrappers names its request as one of the
    known ALSA, framebuffer, tty and network constants;
  - R6, no RTC, OCOTP or POWER register address, in any case;
  - R7, no `dd of=`; no write into `/proc` or `/sys` from shell (a redirection, `tee`, `cp`/`mv`/`ln`/`install`, also
    through a variable that holds such a path); in C, every `/proc` or `/sys` literal must be one of its file's
    reviewed read-only ones, and none on a line that opens for writing.

  The logger is checked too, line by line against an exact allowlist for its one `cat /dev/mtd0`, its three
  `kobs-ng` lines and its `regutil` reads; only the text of its log and echo messages is skipped (see
  `static_rules.py`). `--selftest` plants 73 violations, each of which must be caught by the rule it breaks; the
  clean tree must pass, and the command line must fail a planted copy given as its `ROOT`. The audit replaces the old
  ioctl check in `verify.sh`, which ended in `! grep -l … file list` and so also passed when the files were missing.
- **`static_rules.py`**, the logger's text rules, gained:
  - exactly one `/dev/mtd` mention; no `/dev/mem`, `/dev/kmem`, `/dev/ubi*` or `/dev/mtdblock*`; no `..` path
    component; `cp` and `mkdir` only into the report folder;
  - nothing runs from inside quoted text: no `$( )` at all, and a backtick may run only `up`, `memfree`, `avail`,
    `cat` or `pidof`;
  - no command that runs another: no `eval`, `exec`, `.`, `trap`, `env` or `time`; `nice` only as `nice -n 19` +
    `kobs-ng`, `cat` or `md5sum`; `sh` only as `sh -n` of the two dry-run files or `sh` of the dry-run checker;
  - the `kobs-ng` rule on every line, with only message text blanked (it used to skip whole `log` lines);
  - at most five `sync` (SAFETY B5).

  Every problem carries a rule id, and `--selftest` plants 31 mutations, each of which must be caught by the rule it
  breaks (not merely by some rule).
- **`test_logger.sh`** (46 checks) runs every scenario in its own PID namespace, so a stray `kill 1` or `reboot`
  would end a stand-in init, never the PC's. Every tool the logger must never run (`reboot`, `poweroff`, `halt`,
  `killall`, `u`, `/create_ubi.sh`, every flash, NAND and UBI tool) is replaced by a stub that records the call, and
  `sync` is counted. The last two checks: a whole report syncs at most six times, and across all 16 scenarios every
  `kobs-ng` call has one of the three allowed forms, every `regutil` call one allowlisted address, and no forbidden
  tool ran.
- **The player's ioctl path:** `mdj_out_ioctl()` (`player/src/mdj_output.h`) now refuses anything but the four audio
  ioctls with EPERM before the driver sees it; the unit-type query is the one other path and is hard-wired.
  `ledproto_test.c` checks the refusal for 18 command numbers (55 checks). Every call site passes a constant the
  compiler proves allowed, so the shipped binaries didn't change by a byte.
- **The player's settings file** has no path until a stick sets one, and nothing is read or written before that.
  The default used to be `/mnt/settings/mdj_settings.txt`, on the stock app's settings UBIFS. It was never written
  (a save needs a writable stick), but one relaxed condition would have made it a NAND write (second round).
- **`single_open_shim.c`** (the test shim of SAFETY C1/D1) intercepts `fopen`, `fopen64`, `freopen`, `freopen64`,
  `creat` and `creat64`, not only `open`. It judges the path in its absolute, normalised form, follows symlinks, and
  checks the device number of every descriptor that opens (mem, kmem, port, mtd, mtdblock). It also refuses any open
  for writing under `/proc` or `/sys`. `single_open_test.sh` proves 12 ways in are refused (`//`, `/./`, `..`, a
  relative path, `openat`, `fopen`, `creat`, a symlink, two writes into `/proc` and `/sys`) and a read of `/proc` is
  not; the player's device path then runs under it with no refusal.
- **`extract_rootfs.sh`** (new) unpacks the stock rootfs with the vendored 2.6.31 kernel code on every run.
  `CK_BUSYBOX_ROOT` defaults to it, so the real-BusyBox legs no longer depend on a manual setup.
- **`kobs_imgverify.sh`** (new) runs the unit's own updater (stock `kobs-ng imgverify` under qemu) on images. It needs
  at least one image and resolves paths before it changes directory. `verify.sh` runs it on every image and on two
  damaged copies it must refuse (trailer, header). `kobs-ng` checks every ROM rule except the LOAD CRCs, so it is one
  of four checkers, not a substitute for the others (SAFETY A2).
- **`tools/mdj_report_check.py`** was ported onto `sbv2_pack.py` and warns when `--stock` isn't Gemini's file.
  `tools/test_report_check.py` (new) tests it on synthetic reports:
  - copy #1 written across a bad block, with no `fw_copy1.sb` (the low-RAM path): G1 PASS must come from the copy
    the checker cuts out of `mtd0_boot.bin`, with the image's sha256 on that line;
  - the same with the unit's extract present: G1 PASS from both;
  - copy #1 erased and refused: G1 FAIL;
  - NAND_SECONDARY_BOOT set: ALERT.
- **`firmware/test_firmware.py`** (new, 36 checks): the image tooling must fail closed. It covers a non-stock input;
  ROM-valid images changed in another LOAD, in the kernel before or after the initramfs, in the header, or in the
  gzip flags; a reference that isn't stock; the cpio check against a changed stock record, an appended symlink,
  setuid file or `..` name, a file under a stock symlink or over a stock directory, and junk; `append_and_pack`
  against every member it must refuse; a build whose verification fails (no output, no `.partial`); the stock file
  as the output or as `OUT.partial`, and a directory as the output.
- **`verify.sh`:**
  - A **release run** is one with no `MDJ_DEV=1`. In it, a leg SAFETY relies on can't be skipped: a missing
    prerequisite (root, binfmt_misc with qemu-arm, a working qemu) is a FAIL. The only skips allowed are player legs
    (real tracks, artwork, fonts), and the last line says which images the run clears: a run with such a skip clears
    the instrumentation image, not a player image. `MDJ_CLEAR=player` makes those legs required, so that an exit
    code of 0 alone clears a player image. A development run never exits 0.
  - It stops at once if the first argument isn't Gemini's stock file. A `CK_BUSYBOX_ROOT` given to a release run
    must hold the stock BusyBox, `kobs-ng` and libraries.
  - Each check runs in a subshell, so an `exit` inside one is that check's FAIL, never the end of the run.
  - Pass counts are exact: `checker_test.sh` 58 under BusyBox and under dash (with no PID-namespace skip),
    `boot_soak.py` 24/24, the stick test's full line, the selftests' plant counts. The dash leg runs without
    `CK_BUSYBOX_ROOT`, so it really is dash. A CPU budget whose count comes back empty is a FAIL.
  - The qemu gate for the ARM sections is a trivial ARM binary; a failing test binary is a FAIL, not a skip.
  - All five shipped binaries are built twice and compared, not two of them.
  - It ends by checking that the run left the tree as it found it: every file, directory and link outside `logs/`.
- **Docs:**
  - `docs/SAFETY.md`: the rules, each with the check that enforces it;
  - `docs/RELEASES.md`: every firmware file by sha256, CLEARED, WITHDRAWN, NEVER FLASH or TEST ONLY;
  - `setup.sh`: the pinned toolchain (zig 0.17.0, zopfli 0.4.3);
  - a root `README.md`.

## 5. The independent reviews
Two reviewers that hadn't seen the work took four rounds: the first reviewer the restructured tree, the second
reviewer the fixes, three times over. Each round got a fresh snapshot of the tree, the stock file and the released
image, with one job: break the claims. No round found a BLOCKER: nothing let a bad or unchecked image reach the unit,
and the cleared image is exactly what it claims. The first reviewer checked that with its own decrypt and parse code:
- header, section table, key dictionary, boot TAG and every byte outside the section identical to stock;
- in plaintext, only the kernel LOAD's checksum, its CRC and bytes inside the 7,342,846-byte initramfs region differ;
- every command checksum, all 82 LOAD CRCs and the trailer valid;
- the gzip with flags 0, ending at byte 7,054,172, and zeros after it;
- stock's 629 cpio records byte-identical, plus the 4 appended ones, then the stock trailer;
- each appended member equal to this tree's source or build.

**First round: 8 SHOULD-FIX, checks weaker than they claimed and docs that could mislead.** All fixed:

| # | finding | fix (§4) |
|---|---|---|
| 1 | `verify.sh` could end "0 failures" with safety legs skipped: the logger test without binfmt, the wrapper scenario without PID namespaces, every ARM leg when one test binary failed under qemu | release runs; counted skips; `need()`; exact pass counts; a trivial-binary qemu gate |
| 2 | `brick_audit.py` missed 27 planted violations: `/sbin/reboot`, `kill -TERM 1`, `system("reboot")`, ioctl numbers in decimal or as `_IOW()`, lower-case register addresses, device names built in strings, C writes to `/proc` | R1–R7 widened; all 27 among the plants |
| 3 | the logger's rules didn't cover device paths as arguments: `cp … /dev/mtd1`, `cat /dev/mem`, `"$D/../../../dev/mtd1"` | new `static_rules.py` rules; brick_audit checks the logger line by line |
| 4 | the builders wrote in place before verifying, and `-o` could be the stock file: the un-brick image could be silently replaced | verify first, then rename; refuse the stock file and updater names |
| 5 | the bad-block case of `test_report_check.py` passed without exercising the bad-block code: a checker without the skip still passed | the low-RAM case with no extract, the image's sha256 asserted on the cut line |
| 6 | SAFETY allowed step G when copy #1 is bad; BRINGUP skipped G/F before the player | "no working copy #1 or recovery fused off: F, not G"; BRINGUP defers to SAFETY §4 |
| 7 | `kobs_imgverify.sh` failed every relative path and passed with no image | paths resolved first; at least one image required |
| 8 | "no NAND or memory device is ever opened" overclaimed: the shim saw `open()` only | the shim covers `fopen`/`creat`; the claim narrowed |

Its notes were fixed too: the stock check moved into `append_and_pack`; the legacy write paths removed; the RELEASES
check reads the CLEARED row, not just the hash; damage of the header as well as the trailer; determinism for all five
binaries; the `anlz_read` builds unconditional; zopfli pinned; no `__pycache__` in the tree; `--stock` checked by the
report checker; the doc lines it named.

**Second round, the second reviewer on those fixes: 5 SHOULD-FIX.** It confirmed findings 5, 6 and 7 fully fixed
and the others fixed for the cases the first round listed, re-ran the first round's 27 plants (all caught now), and
found:

| # | finding | fix (§4) |
|---|---|---|
| 1 | a command inside a log message passed all three logger checks: `` `kobs-ng --version` `` or `$(kobs-ng init)` inside `log "…"`; the test logger then passed 44/44 with the call recorded, and ran as root without a PID namespace | no `$( )`; backticks only for five helpers; the `kobs-ng` rule on every line; no command that runs another; PID namespaces, tool stubs and an audit of every call |
| 2 | 14 realistic forms the audit missed: `kill -s TERM 1`, `killall -TERM init`, a `/proc` path in a constant or a helper or split over two lines, a write through `"$SYSUSB/…"`, `cp` onto `/proc`, the settings UBIFS, `/create_ubi.sh`, `u`, `pfiflash`, an ioctl number from `argv` or built from halves; and the player's default settings path on that UBIFS | R1–R5 and R7 widened, the flash-tool list taken from the stock rootfs, all 14 among the plants; the settings path empty until a stick sets one |
| 3 | the builders' temporary file: a stock file named `OUT.partial` was overwritten (and `verify()` then compared the image with itself) | `OUT.partial` created new; a stale one refused; `verify()` refuses a non-stock reference and the same file |
| 4 | the `static_rules` selftest didn't prove its `..` rule: with the rule disabled it still passed, because another rule caught that plant | rule ids; each plant must be caught by its own rule; a `..` plant only that rule catches |
| 5 | SAFETY said a release run skips no leg it relies on, while D4's soak needs `MDJ_REAL`, a plain skip | a release run with a player-leg skip clears only the instrumentation image; a player image needs 0 skips |

Its notes, all fixed: the gzip flags checked in `verify()` too; appended members limited to plain regular files under
plain paths (`append_and_pack` and `verify()`); the shim's path spellings, symlinks and device numbers; the exact
checker count; empty CPU-budget counts; `CK_BUSYBOX_ROOT` checked; directories and links in the tree check; a
development run's exit code; the `sync` count of B5; `mdj_output.h` no longer exempt as a whole; SAFETY E2 now warns
about Gemini's helper scripts; BRINGUP's "checksums and signature" (there is no signature, and the updater doesn't
check LOAD CRCs); this addendum's credit for the damaged copies (`verify.sh` makes them).

**Corrections to earlier claims:**
- Addendum 44 §5: "copy #1 placed across a bad block was recovered byte for byte". The checker did that, but the test
  then passed for a different reason: G1 PASS came from the `fw_copy1.sb` extract. The test now exercises the cut
  (first round, finding 5).
- Addendum 44's logger was reviewed as "pinned" by `static_rules.py`. Its shipped text is clean (no `$( )`, and its
  backticks run only `up`, `memfree`, `avail`, `cat` and `pidof`), but the rules would have let a command inside a log
  message through (second round, finding 1). The cleared image is unchanged: the hardened rules pass it.
- The first draft of this addendum said `append_and_pack` refused non-stock input and that it was the one build path.
  At the time the check sat in the builders' callers and two legacy write paths remained. Both are now true.

**Third round, of the second round's fixes: no BLOCKER, 1 SHOULD-FIX.** The second reviewer confirmed all five of
its findings and its notes fixed, re-ran its evidence (its 7 logger plants and 14 audit plants are all caught, each by
the intended rule; the planted logger now fails `test_logger.sh` twice), rebuilt `d99cfa89…` through the new write
path, and cross-built the player to `f07ed940a25d5057…`. It found:
- `brick_audit.py ROOT` audited its own tree, not `ROOT`: an argument-parsing slip in the `--stockroot` change. The
  gate in `verify.sh` was not affected (it audits its own tree, and the selftest calls the audit directly), but the
  documented command line passed any tree it was given, a missing one included. Fixed; the selftest now runs the
  command line on a planted copy and on a missing tree, and both must fail.

Its notes, all fixed: a directory as `-o` left a verified `.partial` behind (`output_guard` now refuses an output
that isn't a regular file, and the rename sits inside the checked block); `verify()` now re-checks on the image what
`append_and_pack` enforces on the members; writes into `/proc` and `/sys` are refused by the test shim at run time,
since a path built under an allowlisted directory and opened for writing on another line escapes the text audit;
`MDJ_CLEAR=player` gives a player image an exit code that means "cleared" on its own; `CK_BUSYBOX_ROOT`'s libraries
are compared too.

**Fourth round, of the third round's fixes: no BLOCKER, 1 SHOULD-FIX.** All six confirmed (the audit's command line
on a missing tree, on planted copies and on the clean tree; a directory and a dangling symlink as `-o`; 36/36 tooling
tests; the shim's refusals with the player's device path still clean). It found that `MDJ_CLEAR=player` could still
pass without the soak: §6's stick-layout block, which holds `soak_run.py` (SAFETY D4), had no `else`, so a `MDJ_REAL`
without `stick/` dropped it without a line. Fixed with a player skip, and the same silent gap closed in §8: the ARM
real-track session and the syscall audit against Linux 2.6.31 printed nothing without `MDJ_REAL` (in the old
`verify.sh` too); they now count as player skips. These last changes, two `else` branches and a usage line, touch no
boot-path code, so they weren't sent for another review (G2).

## 6. What changed on the unit's side, and what didn't
- **The cleared image is unchanged:** `mdj_instrument_v2.gci` still hashes to `d99cfa89…`, rebuilt by every run.
  The logger, the probe, the dry-run checker and wrapper in it are the same bytes.
- **The probe's vacuous malloc test** (Addendum 44 §1) stays as it is in `player/onbox/mdj_probe.c`. The cleared v2
  image carries exactly this probe and must stay reproducible from the tree. The fix goes in with the next image that
  carries the probe (it went in with Addendum 58 §18's second round). For the same reason the builder doesn't pin the
  probe's hash; the v2 hash pins it.
- **The player's source changed in three places:** the dead `MDJ_WAVE_HIRES` hooks left `mdj_wave.h`, and
  `mdj_out_ioctl()` gained its allowlist, neither of which changed a byte of the binary; and the settings path no
  longer defaults to the NAND, which did. `mdj_player.armv5` is now `f07ed940a25d5057…` (was `e3e55db87ef49304…`).
  No player image is cleared, so nothing on the release list changes. `mdj_probe`, `mdj_netd`, `mdj_input_test` and
  `mdj_output_test` are byte-identical to the uploaded ones.
- **The checker and the wrapper** are unchanged.

## 7. Results
- **The tree as uploaded:** `logs/verify_original_tree.txt`, 109 passed, 0 failed, 1 skip (no `MDJ_REAL`).
- **The tree as delivered:** `logs/verify_restructured.txt`, a release run (no `MDJ_DEV`) with the same inputs: 0
  failures. Its skips are the player legs that need `MDJ_REAL`: the real-track checks of §6, and the ARM real-track
  session with the syscall audit of §8, which the old `verify.sh` left out without a line. So the run clears the
  instrumentation image and not a player image, as its last line says.
- **What that run covers:**
  - the five on-box binaries, each built twice, identically;
  - `mdj_instrument_v2.gci` rebuilt byte for byte (`d99cfa89…`);
  - the brick audit with its 73 plants and the stock-rootfs tool check;
  - the static rules with their 31 mutations;
  - the firmware tooling tests (36 checks);
  - the logger test (46 checks) on the members taken out of the built image;
  - the checker under the box's BusyBox and under dash (58 each), and the boot soak (24/24);
  - every image through the four independent checkers and the unit's own updater;
  - a tree left exactly as it was found.

## 8. Still open
- The `MDJ_REAL` legs (real tracks: decode, RSS growth, artwork) haven't run in the new layout, because the MP3s
  aren't in the uploads. They need `MDJ_REAL=dir` with the files listed in `verify.sh` §6, and a player image can't
  be cleared without them.
- On the unit: BRINGUP §1–§3, then the SAFETY §4 gate on the report. Nothing in this addendum changes that order.
- No player image is cleared. The first one is the opt-in build (Addendum 43 H), after the gate and after F or G.

# Addendum 46 — the real tracks: every leg of verify.sh runs; which of Addendum 45's fixed bugs could have bricked the unit

## 1. The real-track corpus, laid out as `MDJ_REAL`
The owner uploaded `mdj900-real-tracks.zip`:
- `tracks/`: the three MP3s ([track A's title] 417.8 s, [track B's artist] 151.4 s, [track C's title] 355.7 s);
- `rekordbox_sidecars/`: each track's `.DAT`, `.EXT` and `.2EX`. The `.DAT` and `.EXT` files are byte-identical to the
  ANLZ files uploaded with the export ([track A's title] `1791413882611_*`, [track C's title] `1791413910571_*`, [track B's artist]
  `1791413923108_*`);
- `cover_art/`: `a46` and `a179`, each with its `_m` size.

The stick layout of the real-track legs comes from the rows of the uploaded `export.pdb`:

| track | pdb row | analysis (`PIONEER/USBANLZ/…`) | audio (`Contents/…`) | artwork |
|---|---|---|---|---|
| [track A's title] | 134, 417 s | `P000/00000D32` | `[track A's artist]/[track A's album]/[track A's file name]` | `a46` (`Artwork/00003`) |
| [track B's title] | 522, 151 s | `P006/0000C17C` | `[track B's artist]/[track B's album]/[track B's file name]` | `a179` (`Artwork/00009`) |
| [track C's title] | 78, 355 s | `P02B/00007487` | `UnknownArtist/UnknownAlbum/[track C's file name]` | none |

Row 260 is another version of the [track B's artist] track (180 s); the corpus has the 151-s one of row 522.
`player/tests/real_dir.py CORPUS export.pdb DIR` makes the directory. It copies everything and links nothing, so a test
that writes into its copy of the stick (settings, cue write-back, the FLAC swap of the soak) can't reach the corpus.

## 2. Every leg ran
`logs/verify_real_tracks.txt` is a release run with `MDJ_REAL` and `MDJ_CLEAR=player`: 0 failures, 0 skips. The legs
that had never run in the new layout:
- §6, on the host: the MP3 time axis against rekordbox's, 300 seeks on the real files, the real VBR session, the
  3-band waveform render, the library session on the stick layout, settings persisting on the stick, My Settings,
  AUTO CUE levels, USB hot-plug, lossless copies of [track A's title] (FLAC, WAV, AIFF, 48 kHz FLAC) through the hot-plug
  session, the diagnostics dump, the CDJ behaviours, artwork through the library and against Pillow;
- §6, the soak (`soak_run.py`, 5-minute sessions): the RSS-growth leg that SAFETY D4 names;
- §8, under qemu-arm: the real-track session on the ARM build, and the syscall audit of the player, probe and netd
  against the Linux 2.6.31 table.

The first run with the tracks passed every one of these and failed one check: the last one, that the run leaves the
tree as it found it. Eleven sim runs had no `--shots`: the hatch sessions, the settings and AUTO CUE legs, and the
syscall audit's trace. The `SHOT` lines in the library and real-session scripts then wrote eight screenshots into
`player/`, the working directory. Those are the PPM renders Addendum 45 removed from the uploaded tree as clutter. Every sim run now passes `--shots` (in
`verify.sh`, `syscall_audit.py` and `soak_seeds.py`), and the second run is the one in the log.

So the `verify.sh` gate now holds for any image, a player image included. Clearing one still takes the other steps of
`docs/RELEASES.md`: the opt-in build, which doesn't exist yet, an independent review, and its turn in SAFETY §4 (after
the v2 report's gate, and after F or G). The last line of `verify.sh` now says "the verify.sh gate holds for …"
instead of "a release run for …", because the run is one of those steps, not all of them.

## 3. Which of Addendum 45's fixed bugs could have bricked the unit
None could have done it by itself, and none touched anything flashed or about to be flashed: `mdj_instrument_v2.gci` is
byte-identical before and after every fix, and its logger was clean all along (the second reviewer read it for exactly
that, and the hardened rules pass it). Most fixes closed holes in the safety net: checks that could pass without testing anything, an audit
that would have missed a future mistake. Four could have contributed to a brick through a later human step:
- **SAFETY §4's step-4 wording** (first round, finding 6) allowed step G when copy #1 is bad. G deliberately boots copy
  #1 by setting a ROM bit by hand. With a bad copy #1, and a bit that may survive power-off (§5 lists that as unknown),
  that is a hard brick. No G procedure had been written, so nothing could be run from it.
- **The builders could write over the stock file** (first round, finding 4; second round, finding 3). The PC would
  have lost its clean un-brick file. With the player builder, a NEVER FLASH test image could have sat under the stock
  file's name, and a later "back to stock" flash of it would be a soft-brick risk: the player owns the boot with no
  opt-in. The sha256 check of BRINGUP §0 before every flash would have caught it, and the builders were only ever run
  here.
- **The old image writers without checks** (`initramfs_rebuild.py --demo`, `sbv2_pack.py --section -o`; first round,
  notes). An image from them could pass the ROM's rules and still carry an initramfs the kernel can't unpack: a panic
  at every boot, `kernel.panic=1` rebooting forever, the stock app never up. That is a hard brick. They were never used
  for an image offered for flashing, and they are gone.
- **The holes in the audit and the logger rules** (first round, findings 2–3; second round, findings 1–2). They would
  have let a future edit through: a `kobs-ng` call with another first argument reaches init_main, which rewrites the
  boot area (hard-brick class); a `reboot` or `kill 1` in the boot path is a reboot loop (soft brick). No such edit
  was ever made.

Not brick-capable:
- **The settings path on `/mnt/settings`.** That is the stock app's settings volume on mtd1, not the boot partition.
  It isn't even mounted while the player runs, and a file written there is an ordinary filesystem write. It was fixed
  because the rule is "no writes to NAND at all".
- **The `u` and `/create_ubi.sh` warnings of SAFETY E2.** They matter only with a root shell on the unit, which the
  owner doesn't have: `mdj_netd` is only in player images, and serial needs the case open. `u` runs `kobs-ng -d` on a
  network file (the init_main class); `/create_ubi.sh` erases mtd1, the settings, not the boot area.
- **BRINGUP's "checksums and signature"**, which overstated what the updater checks (not the LOAD CRCs). The project's
  images pass four LOAD-CRC checks, and the hash check of BRINGUP §0 keeps any other file off the unit.
- **Everything else**: test and process gaps, and the logger test's missing PID namespace. That one risked the PC
  running the test, never the unit.

## 4. Still open
- On the unit: BRINGUP §1–§3 with `mdj_instrument_v2.gci`, then the gate of SAFETY §4 on the report.
- No player image is cleared, and the opt-in build (Addendum 43 H) doesn't exist yet.

# Addendum 47 — the full soak on the restructured tree: 4 hours, 80 seeds, 480 boots

The owner asked for "a full full soak again". It ran on the night of 2026-10-11, on the tree of Addendum 46, with the
real tracks (`MDJ_REAL` from `player/tests/real_dir.py`). The reports are in `docs/reports/`.

## 1. What ran, and the results
| run | what | result |
|---|---|---|
| `soak_run.py --minutes 60 --short 60` | the canonical judged hour, with determinism, ASan/UBSan/LSan and the ARMv5 build under qemu also at 60 minutes (the 2026-10-09 run gave those 10) | all checks pass, 14 min |
| `soak_run.py --minutes 240 --short 10` | 4-hour track and library sessions (169 loads, 49 USB pulls); the memory-growth leg 10 min against 240 min | all checks pass, 11 min |
| `soak_seeds.py --seeds 3-34 --flac-seeds 3-10 --asan-seeds 3-6` | 80 one-hour sessions: 32 MP3 track hours, 32 library hours, 8 FLAC hours, 4 + 4 hours under the sanitizers; 1,371 loads and 464 USB pulls over the 36 library hours | 80/80, 35 min |
| `boot_soak.py --boots 480 --seed 2026` | 480 randomised boots of the checker under the box's real BusyBox, each against an independent model of its policy | 480/480 (305 ended in the stock app, 160 in the player, 15 in an override), 22 min |

Every track hour stayed bit-exact against the sequential decode outside loops and jog, and every session's underruns
stayed within its far jumps: at most one period of silence per needle jump, none anywhere else. No sanitizer report
came in over 9 hours under ASan/UBSan/LSan. The ARM build matched its own reference decode for an hour under qemu.

## 2. What the soak itself turned up
- **A harness bug in `boot_soak.py`, not in the checker.** The first attempt stopped at boot 138 of seed 2026: the
  world drew the hatch both as a file and as a folder named `MDJ_STOCK`, which no volume can hold. The builder then
  tried to make the folder over the file. It now keeps the file (both mean "hatched" to the checker and to the model),
  and the rerun is the 480/480 above. The 24 boots of `verify.sh` (seed 7) and Addendum 42's 240 never drew it.
- **`--short 60` made the 60-minute run's memory-growth line vacuous:** it compared a 60-minute peak with a 60-minute
  peak. The 4-hour run measured growth properly (10 against 240 minutes: none), and `soak_run.py` now says it can't
  measure growth when `--short` isn't shorter than `--minutes`.
- **The glibc host build's library peak was 27 MB over 4 hours, against 20 MB over one.** The session's memory sampled
  every second shows one step, from 19.3 to 27.2 MB about two thirds in, and flat after it. `MALLOC_ARENA_MAX=1`
  keeps the step; a fixed mmap threshold (`glibc.malloc.mmap_threshold=131072`) removes it, and the RSS then goes up
  and down. So it is glibc's dynamic mmap threshold keeping freed blocks in its heap, not a leak, as `soak_run.py`'s
  memory comment already said. The 32-bit musl build, the box's allocator, stays flat at ~16.5 MB for the whole 4
  hours (`docs/reports/memory_glibc_step.txt`). SAFETY D4 now records that figure.

## 3. Still open
Unchanged: on the unit, BRINGUP §1–§3 with `mdj_instrument_v2.gci`, then the gate of SAFETY §4 on the report.

# Addendum 48 — the fuse words decoded: the checker answers G2 itself; the stock kernel's own fuse interface fenced off

The owner approved the next step after the soak: decode the OCOTP words the v2 report reads, so that
`tools/mdj_report_check.py` answers gate item G2 ("USB recovery not disabled by fuse") itself. Until now it printed
ROM0–2 raw and said to decode them against the reference manual. A wrong "not disabled" could send someone into step
G on a unit with no recovery path, so the bar was set first: no bit position is taken from one source alone.

## 1. The source
The reference manual, IMX23RM Rev. 1 (11/2009, 1,612 pages), from two GitHub copies: `samarjit/MyIMX233`
(`ReferenceSch/IMX23RM.pdf`, sha256 `dfd152c5…`) and `OLIMEX/OLINUXINO` (`DOCUMENTS/iMX233-PDFs/IMX23RM.pdf`,
`3c7a060b…`). The files differ; their text is identical. (nxp.com isn't reachable from the build machine, and the web
reader stops after the manual's front matter.) Two chapters describe the words:
- **ch. 35, the boot ROM:** Table 35-4 (ROM0), 35-5 (ROM1), 35-6 (ROM2), 35.9.3 (USB IDs) and 35.9.4 (recovery mode):
  "If the DISABLE_RECOVERY_MODE OTP bit is blown, then USB boot mode is disabled completely. Attempts to enter USB boot
  mode via boot pins, OTP, or recovery methods will result in a chip power-down."
- **ch. 7, the OCOTP registers:** Tables 7-54 (ROM0), 7-56 (ROM1), 7-58 (ROM2), 7-70 (VERSION = 0x01040000); ch. 6
  Table 6-71 for DIGCTL_CHIPID (0x3780 in the top half, the silicon revision in the low byte).

| ROM0 bits | ch. 7 (Table 7-54) | ch. 35 (Table 35-4) |
|---|---|---|
| 31:29 | BOOT_MODE (31:24, "encoded boot mode") | Undefined |
| 28, 27:24 | BOOT_MODE | TBM0, BM3:BM0 (the boot-pin code of Table 35-3) |
| 23, 22 | ENABLE_PJTAG_12MA_DRIVE, USE_PARALLEL_JTAG | same |
| 21:20, 19:14, 13:12, 11:8 | SD_POWER_GATE_GPIO, SD_POWER_UP_DELAY, SD_BUS_WIDTH, SSP_SCK_INDEX | same |
| 7 | RSRVD3, "do not blow" | not listed |
| 6, 5, 4, 3 | DISABLE_SPI_NOR_FAST_READ, ENABLE_USB_BOOT_SERIAL_NUM, ENABLE_UNENCRYPTED_BOOT, SD_MBR_BOOT | same |
| **2** | **RSRVD2, "do not blow"** | **DISABLE_RECOVERY_MODE** |
| 1, 0 | RSRVD1, RSRVD0, "do not blow" | not listed |

ROM1 is the NAND and SD-card word (NUMBER_OF_NANDS 2:0, BOOT_SEARCH_COUNT 11:8, alternate GPMI pins and pull-ups 29:17,
SD start-up tweaks 16:13 in ch. 7 only, reserved 7:3 and 31:30). ROM2 is the USB vendor and product ID the ROM shows in
recovery mode (31:16, 15:0). Bits 3 and 21:20 match what Olimex blows on its boards and what the i.MX23 BSP guide gives
for SD boot.

## 2. What the sources disagree on, and how the verdict copes
1. **ROM0 bit 2.** Only ch. 35 names it; ch. 7 calls it reserved. No other source places a recovery fuse: Freescale's
   own i.MX23 Linux header (`arch/arm/mach-mx23/include/mach/regs-ocotp.h` of the 2.6.35 BSP, generated from the
   register XML) also says RSRVD2; U-Boot's `regs-ocotp.h` and the i.MX28 bootlets' header are the i.MX28's and don't
   name bit 2; the i.MX23 bootlets and Rockbox define ROM0 as 32 raw bits. The ROM's own error list
   (`IMX23_ROM_Error_Codes.pdf`, generated from the ROM source) has `ERROR_USB_RECOVERY_DISABLED` (0x8050200D): the
   feature exists, its bit isn't given there.
2. **ROM0 bits 31:29, 7, 1, 0:** ch. 7 makes 31:29 part of BOOT_MODE and 7, 1, 0 reserved; ch. 35 calls 31:29 undefined
   and omits the rest.
3. **The recovery-mode USB ID.** 35.9.3 says 066f:3700. Linux (`hid-ids.h`: `USB_DEVICE_ID_SIGMATEL_STMP3780`, with a
   HID quirk for "i.MX23 ROM recovery") and Rockbox's `sbloader` ("i.MX233 / STMP3780") use **066f:3780**. 0x3700 is the
   STMP3700's. The checker names 066f:3780 and quotes the manual's.
4. **ROM2 with a VID field of 0:** Table 35-6 says the default VID is used then; 35.9.3 says the whole word is. The
   checker prints both readings.
5. Smaller, not used by the verdict: SD_POWER_UP_DELAY 0 is 0 ms (ch. 7) or 20 ms (ch. 35); BOOT_SEARCH_COUNT counts
   blocks "read" (ch. 7) or "skipped, 0 means 4" (ch. 35).

**The rule**, fail-safe:
- **`regs.txt` is read strictly** (`fuse_regs()`). Each of the five registers must be on exactly one line, exactly as
  the logger and the stock `regutil` write it: the name, `REG 0x` and its own address, `VAL: 0x`, eight upper-case hex
  digits, nothing after. Anything else is a doubt. No checksum covers `regs.txt` (`md5.txt` covers the firmware copies
  and the boot partition).
- **UNKNOWN** unless the reads look right: DIGCTL_CHIPID is 0x3780 00 rr with rr 0–4 (TA1–TA5: TA5 is in the errata,
  IMX23CE Rev. 3), OCOTP_VERSION is 0x01040000, all five registers were read, and no word reads 0xBADABADA (what the
  controller returns for a read it refuses; its bit 2 is clear, so a naive decode would pass it).
- **FAIL** if ROM0 bit 2 is set, whatever else.
- **UNKNOWN** if any bit either chapter leaves unexplained is set: ROM0 0xE0000083 (31:29, 7, 1, 0) or ROM1 0xC00000F8
  (31:30, 7:3; since Addendum 49 also 16:13, which only ch. 7 names: 0xC001E0F8).
- **PASS** otherwise. UNKNOWN counts as FAIL: step F, as SAFETY §4 now says.

If ch. 35 has the bit right, bit 2 is checked. If it put the bit in the wrong place within ROM0–1, the fuse sits on a
bit ch. 7 doesn't explain, and those are checked too; escaping takes both chapters wrong at once. A PASS still rests
on three things the report can't show:
- **The fuse is in ROM0–1, as ch. 35 says.** v2 doesn't read ROM3–7: ch. 7 reserves most of their bits and describes
  nothing in ROM4–6.
- **The shadows equal the fuses** (§4).
- **`regs.txt` arrived intact.** A damaged line is refused, but a corruption that still reads well isn't caught. So
  step G starts by confirming G2 on a second report (SAFETY §4).

A later instrumentation image could read ROM3–7 and HW_OCOTP_LOCK too, and the rule would require their reserved bits
clear. That image would need its own clearing.

## 3. The independent cross-check
An agent that hadn't seen the decode worked from the sources alone. It read the tables as rendered page images
(PDF pages 325–328 and 332 for ch. 7, 1370–1373 and 1402 for ch. 35) instead of trusting text extraction. It compared
the two copies: same text, and the key pages render alike but for the header logo. It went through the downloaded
headers and searched the web (21 calls). It found the same layout, the same bit-2 disagreement and the same ID
discrepancy, and proposed the same rule with the same two masks before seeing mine. Its one new point is §4.

## 4. Are the words the fuses?
The report reads the shadow registers, which load from the fuses at reset (7.3). They equal the fuses unless software
rewrote them since: a ROM shadow stays writable until HW_OCOTP_LOCK.ROM_SHADOW (bit 10 of 0x8002C120) is set, and v2
doesn't read LOCK. On this unit nothing we found rewrites them:
- in the stock rootfs only `regutil` can write a register, and nothing names it (no script, no binary); only `regutil`
  and libc name `/dev/mem`, and the stock app doesn't;
- the stock kernel's OTP driver (§5) programs fuses through CTRL/DATA and then reloads the shadows from them; it never
  writes a shadow;
- the stock bootlets only read CUSTCAP, and the kernel's other OCOTP constant is a resource table (the second review,
  §7, disassembled both);
- our code writes no register at all (C3).

## 5. Found on the way: the stock kernel can blow fuses from user space
SAFETY C4 said a fuse write needs `/dev/mem` writes. That was incomplete. The decrypted stock image carries Freescale's
"unique ID" OTP driver: the strings `otp_open`, `otp.otp_full`, `unique_id.unlock`, "Cannot open OTP in WRITE mode",
"Dry-run: writing 0x%08lX => [%ld]" are in it, and the stock command line sets neither parameter. What the driver does
is read from its source, `arch/arm/mach-mx23/otp.c` and `arch/arm/plat-mxs/unique-id.c` of the 2.6.35 BSP
(`embeddedTS/linux-2.6.35.3-imx28` on GitHub); the stock 2.6.31 build matches it by those strings only.
- It serves `/sys/uid/otp/id` (and `id.bin`, which refuses writes).
- Once the `unlock` parameter of `unique_id` is set to 1 (it locks again within 3 minutes), a write of `word:value`
  there blows fuses. A `+++` prefix makes it a dry run, though even that changes the clocks as below and reloads the
  shadows.
- With the `otp_full` parameter at 0, the default, words 0–4 are writable: the four customer words and, by an
  off-by-one, word 4, the first crypto-key word. Blowing that one would make every image's key slot stop matching.
- With `otp_full` at 1, which /sys/module also sets, every word is writable, ROM0 included.
- During a write the driver drops HCLK to 24 MHz and VDDIO to 2.8 V.

Our code never touched it: it writes nothing under `/sys` (R7), and the shim refuses that at run time. Now the
interface is fenced off by name:
- **R6** forbids any mention of it, read or write: `/sys/uid`, `uid/otp`, `unique_id`, `otp_full`, after collapsing
  `//` and `/./`. 5 new plants cover it: shell, C with the path split over two literals, a read with an odd spelling, a
  constant in `mdj_netd.c`, and the logger reading it. One R7 plant writes it through a variable. That makes 79.
  Without the new R6 line exactly the 5 R6 plants are missed, and without the normalisation the odd spelling is. The
  plants' payloads are inert (`0:0`).
- **The shim's test** adds two write-opens of it, for 14 refusals in all.
- **SAFETY C4** names both routes.

## 6. What changed
- **`tools/mdj_report_check.py`:** `fuse_regs()`, `fuse_decode()` and the `fuses` section of the report. It shows:
  - the chip and the OCOTP version;
  - in ROM0: DISABLE_RECOVERY_MODE, ENABLE_UNENCRYPTED_BOOT, BOOT_MODE named by Table 35-3, the other fields that are
    set, and the reserved bits;
  - in ROM1: the fields that are set and the reserved bits;
  - ROM2 as the recovery-mode USB IDs;
  - every doubt, then the G2 verdict.
- **`tools/test_report_check.py`, case D:**
  - the masks against hand-computed ones;
  - ch. 7's transcribed fields cover all 32 bits of ROM0 and ROM1 exactly once;
  - each of the 96 bits of ROM0–2 alone;
  - 18 read cases, each checked for its verdict and the reason it gives;
  - 12 spellings of `regs.txt`: CRLF, a lower-case or damaged digit, a digit too many, text after the value, a
    second line, another address, a regutil error, a missing line or file;
  - the command line on a clean report, a blown bit 2, the same report with that digit damaged, and a refused read.

  18 mutations of the decode and its parser each make the test fail: the recovery bit moved, a reserved bit dropped,
  the BADA, version, chip or missing-word check removed, FAIL ordered after UNKNOWN, a field typo, the default ID
  changed, lower case or another address accepted, a second line or a prefix match allowed, the parser's doubts
  dropped, and others.
- **Elsewhere:** `firmware/brick_audit.py` (R6, 6 plants), `player/tests/single_open_test.sh` (2 cases), verify.sh's
  counts and texts, SAFETY (way back 4, C1, C4, §4 steps 3–4, §5), BRINGUP §3–§4, both READMEs.
- **For a future recovery image:** with ENABLE_UNENCRYPTED_BOOT clear, the ROM takes only encrypted images, in
  recovery mode too. The stock image has two key slots, the zero key's and one for a key nobody here knows
  (Addendum 1), and ours keep both. So an image built on stock boots whichever key the chip holds.

## 7. The second review
A reviewer who hadn't seen the work went through the change set, the manual and the kernel source. It found no false
PASS with a `regs.txt` as the logger writes it, and no transcription error.

| # | finding | done |
|---|---|---|
| 1 | blocker: the old lenient parse turned damaged lines into a PASS when ROM0's true value had bit 2 set: a lower-case `c`, a `?`, a digit too many, two ROM0 lines (the last won), ROM0's name on ROM1's address | `fuse_regs()`: exactly one exact line per register; all five cases among the tests, and the reviewer's own crafted reports now give UNKNOWN |
| 2 | "a wrong table can't give a false PASS" left out its assumptions: the fuse in ROM0–1, shadows equal to fuses, `regs.txt` intact | §2 states all three; step G confirms G2 on a second report |
| 3 | the "ROM1 reads 0xBADABADA" case passed through the reserved-bit branch, so it didn't test the BADA check | every read case now names its expected reason |
| 4 | a fourth verdict, NO DATA, was undocumented | gone: a missing word is UNKNOWN |
| 6 | `/sys//uid/./otp` slipped past the new R6 line | spellings normalised; a plant for it |
| 7 | the kernel claims needed precision: the source is 2.6.35, the stock build is matched by strings; a dry run still changes clocks; `id.bin`; "routes we found" | §5, SAFETY C4 |
| 8 | the stock bootlets weren't mentioned in §4 | added |
| 9 | the plants carried a live fuse write (`0x18:0x4` is ROM0 bit 2), and the docs printed the unlock command | inert payloads; the docs describe the parameters instead |

Notes 5 (the verify log didn't exist yet) and 10 (gate item G2 shares its name with working rule G2) are handled by
§8 and by SAFETY §4's wording, "the checker's gate item G2".

## 8. The verify run
`logs/verify_fuse_decode.txt`: a release run of this tree with every leg required (`MDJ_REAL`, `MDJ_CLEAR=player`).
Its header gives the tree manifest before and after.

## 9. Still open
- **On the unit:** BRINGUP §1–§3 with v2. The report's G2, together with G1, now decides F or G.
- **What a fuse word can't settle:**
  - Whether the MDJ's power button can hold PSWITCH at the level the ROM reads as "recovery switch held" (0x3, for
    several seconds while USB is plugged in: 35.9.4).
  - Where the USB switch sits at reset.

Sources: [IMX23RM Rev. 1, copy 1](https://github.com/samarjit/MyIMX233/blob/master/ReferenceSch/IMX23RM.pdf),
[copy 2](https://github.com/OLIMEX/OLINUXINO/blob/master/DOCUMENTS/iMX233-PDFs/IMX23RM.pdf);
[i.MX23 ROM error codes](https://github.com/samarjit/MyIMX233/blob/master/ReferenceSch/IMX23_ROM_Error_Codes.pdf);
[IMX23CE errata](https://github.com/OLIMEX/OLINUXINO/blob/master/DOCUMENTS/iMX233-PDFs/IMX23CE.pdf);
[Linux hid-ids.h](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-ids.h) and
[hid-quirks.c](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-quirks.c);
[Rockbox sbloader.c](https://github.com/Rockbox/rockbox/blob/master/utils/imxtools/sbtools/sbloader.c);
[2.6.35 BSP: otp.c, unique-id.c, regs-ocotp.h](https://github.com/embeddedTS/linux-2.6.35.3-imx28/tree/master/arch/arm);
[U-Boot regs-ocotp.h](https://github.com/u-boot/u-boot/blob/master/arch/arm/include/asm/arch-mxs/regs-ocotp.h);
[Freescale imx-bootlets (Digi)](https://github.com/digidotcom/imx-bootlets);
[AN3885 (i.MX233 vs i.MX25)](https://www.nxp.com/docs/en/application-note/AN3885.pdf);
[Olimex iMX233-OLinuXino-MAXI manual](https://www.olimex.com/Products/OLinuXino/iMX233/iMX233-OLinuXino-MAXI/resources/iMX233-OLINUXINO-MAXI.pdf).

# Addendum 49 — six independent reviews of the whole flow: G shelved, F before H, the gate tightened

The owner asked: "Can we run multiple agents to completely verify this flow and make sure that indeed we are in no risk
of bricking the device". Six reviewers each took one part of the plan, worked alone without seeing the others, and
were told to find a way to brick the unit and to trust no claim in these docs until they had checked it against the
stock image, the binaries, the code or the reference manual. No review can prove that no risk is left. What this one
gives is what was shown safe, what was fixed, and what remains, named.

## 1. The reviews
| area | how | brick path found |
|---|---|---|
| the v2 image and the flash (steps 0–2) | its own SB checker written from Rockbox's `sb.c`/`crc.c`; the unit's kobs-ng under qemu; the vendor kernel's own `zlib_inflate` run under qemu on the exact initramfs region; the cpio record by record; disassembly of the stock app's update flow and of `kobs-ng update` | none |
| the v2 logger at runtime | v2's own rc.local under the box's ash in a chroot with its own binfmt and PID namespace; disassembly of kobs-ng's dump and extract paths and of regutil; the BSP's NAND driver | none in the procedure; three should-fix |
| the gate (step 3) | 26 crafted reports; disassembly of kobs-ng's LDLB/DBBT handling and of the bootlets; RM ch. 35's figures rendered and read | three hard-brick risks, all in what G1 was taken to mean for step G |
| step G | RM ch. 23, 32 and 35; the decrypted stock bootlets and kernel; the control driver; barebox's notes on this ROM and NXP threads | G unsound as planned |
| step H | the H boot path end to end in a chroot of the stock rootfs under the box's own ash; a prototype opt-in checker; the existing tests read critically | one soft-brick risk, in how H would get cleared |
| the rules and the ways back | a content scan of the stock rootfs; the control driver's ioctl table recovered; attempts to slip violations past each check | one soft-brick risk (G doesn't protect H); several should-fix |

## 2. What holds
- **v2 is safe to flash** as far as analysis and emulation can show:
  - every byte outside the initramfs region equals stock, every ROM rule passes, and both key slots still match;
  - the kernel's own inflate code consumes exactly the gzip and yields the 19,185,080 B cpio Python does;
  - the cpio is stock's 629 records, then the 4 members, then stock's trailer;
  - rc.local is the stock file with the logger appended, mode 0755;
  - the bootlets, the kernel and its command line are stock's, and RAM grows by 76 KiB.
- **The updater**, by disassembly:
  - it verifies the whole file with the chip's key before it opens the flash;
  - it writes copy #0, then rewrites the LDLB one block at a time with the same content;
  - it never writes the NCB, the DBBT or copy #1;
  - it sets NAND_SECONDARY_BOOT before the write and clears it 1.5 s after;
  - it shows "Update OK" whatever happened, and never reboots.
- **The logger:**
  - rc.local returns in 0.08 s, and the logger acts only once the stock app has mounted a stick;
  - it writes nothing but the stick and `drop_caches`;
  - kobs-ng's dump and extract paths reach no write, erase or bad-block call, though kobs-ng opens `/dev/mtd0`
    read-write;
  - regutil with one argument does one 32-bit load, and none of the 13 registers changes anything when read;
  - the probe opens no device, and the dry run only reads.
- **The stock kernel:**
  - it has no hardware watchdog driver and no RTC driver;
  - `exportfs.sh`, run once from inittab after rcS, sets `kernel.panic=1`, so a panic before it hangs and one after
    it reboots.
- **The H boot path with no stick**, as one review built it, ends in the stock app under the box's own ash. When the
  checker is killed the wrapper takes over, and only the stick survives a power cycle.

## 3. Step G: why it's shelved
- **Nothing clears NAND_SECONDARY_BOOT** once it is set, except Gemini's updater, right after an update. Two reviews
  found this independently:
  - the bootlets only read PERSISTENT1;
  - the kernel never clears bit 1;
  - the driver clears it only on ioctl FB00(0);
  - `cdmp_next` clears it only around `kobs-ng update`.

  RM Table 35-7 agrees: "set by the ROM boot driver and cleared by the SDK after repair". After G's first half, every
  reset boots copy #1 unless the RTC domain loses power. barebox's notes on this ROM: "If not reset, the ROM seems to
  continue to start from the secondary image which will fail forever."
- **Whether the rear rocker resets that domain is unknown.** RM 32.3.3 powers it from the battery or VDD5V; Fig. 32-3
  says no battery and no 5 V means a power-on reset, which clears the persistent bits. It can be measured without
  writing anything: HW_RTC_SECONDS (0x8005C030) is reset only by a power-on reset, so read it next to
  `/proc/uptime` in two reports either side of a timed power-off. v2 doesn't read it.
- **With the bit set, the ROM reads the second LDLB and DBBT** (RM Fig. 35-3 and 35-9). kobs-ng's view, and G1's, rests
  on the first ones.
- **Copy #1 opens only with the chip's key.** The stock image carries two slots, and copy #1 is most likely an older
  factory build.
- **What copy #1 does once it runs is unknown:**
  - linux_prep rewrites `root=…N` to `N+1` when the bit is set. 6.10's command line has no `root=`, but an older
    one might;
  - an older firmware might reformat mtd1;
  - its kobs-ng might lack `update`, which would send an unknown first argument to `init_main`;
  - it might drive the USB switch the other way.
- **FORCE_RECOVERY:**
  - the RM doesn't say when the ROM clears it;
  - a USB connect timeout exists (ERROR_ROM_USB_CONNECT_TIMEOUT);
  - the switch's position at reset is unknown, and the driver drives GPIO 11 as well as GPIO 27.

  The worst case is a bit that survives a power-down and a recovery mode no PC can reach.
- **A stock unit has no way to set either bit.** inittab's shell is on the serial console only, and the stock app holds
  `/dev/keyb`, which is single-open. A dedicated image would break C2 and C3.
- **The reboot path has never run on this unit.** One review found that `reboot` arms the RTC watchdog through
  `arch_reset` and sets PERSISTENT1 bit 31, and nothing clears that bit. A stock unit never reboots itself, so that
  path is untested.
- **G wouldn't protect H anyway** (§4).

SAFETY §4 step 4 lists what would have to be true before G is reconsidered.

## 4. Why F comes before H
Copy #1 and USB recovery help after a failed flash: the ROM turns to them when copy #0 won't read.

A soft brick is different: Linux boots and the stock app never starts. That gives the ROM nothing to react to.
Entering recovery then takes either software or the recovery switch, PSWITCH held while USB is plugged in. Whether
the MDJ's power button can produce the 0x3 level that needs is unknown. So for H the ways back are our own hatches
and the serial console. SAFETY §2 and §4 now put F before the first player image.

## 5. H: the opt-in path doesn't exist yet
Today's checker runs the baked player when no stick is in, yet `verify.sh`'s last line said "a player image included".
Its verdict now covers the instrumentation image only. SAFETY B3 lists what the opt-in path must do, from the review's
prototype:
- decide right after the hatch, before anything touches a stick;
- match the marker exactly;
- be tested under the box's own ash. The wrapper scenarios ran the checker under the host's dash, because the harness
  root has no `/bin/sh`. Test through the real stock loop and with the default paths;
- keep the wrapper byte-identical to v2's;
- keep the unpacked rootfs within a RAM budget.

v2's dry run checks the parse and the first decisions only, and it runs today's checker, not H's.

## 6. The gate, tightened
| finding | fix |
|---|---|
| G1 passed with the second LDLB or DBBT missing or different, which the ROM's secondary boot reads | both copies of NCB, LDLB and DBBT required, and no "!=" warning |
| G1 passed on the cut when the unit had refused copy #1; on files whose md5 wasn't the unit's; on the cut alone with no reason logged; with copy #1 overlapping copy #0 | the unit's refusal is FAIL; only intact files count; both methods must agree; the cut alone only with a logged skip; extents checked (inside mtd0, no overlap, equal available sizes) |
| G1 said nothing about the chip's key | the checker says whether copy #1 is the stock file, whose key slot this chip boots; otherwise "checked with the zero key only" |
| G3 passed when the dump failed | UNKNOWN without the firmware lines, or when another kobs-ng ran during the report |
| G5 passed when the checker failed to parse ("SYNTAX OK" is a substring of "WRAPPER SYNTAX OK"); `test_logger.sh` had the same match | both anchored |
| G2 treated ROM1 16:13 (named in ch. 7 only) differently from ROM0 31:29 | ROM1 16:13 now count as unexplained: 0xC001E0F8 |
| the boot bits checked bits 0–1 only and weren't a gate item | any set bit of PERSISTENT1 is an ALERT, and the gate requires PASS |

The gate reviewer's 26 crafted reports, run again on the new checker:
- every report that can't vouch for copy #1 gives FAIL, UNKNOWN or NO DATA;
- PASS comes only on the clean baseline and on valid copies that aren't the stock file, which G1 now says plainly;
- one gap remains: an ECC-marginal page in copy #1 that Linux corrected stays invisible, because the kernel's message
  gives no page address.

`tools/test_report_check.py` gained cases C and E for all of the above. Mutations of the new rules each make it fail
(§7).

## 7. Other fixes
- **R2:** pddcustomize, a UBI volume writer, was on no list and matched no name pattern. It's on R2's list now, a plant
  covers it (80 plants), and `--stockroot` also scans file contents: any file that names an MTD or UBI device.
- **`syscall_audit.py`** now reads every traced call of the shipped ARM binaries with its arguments. The shim wraps the
  host build only.
- **C5** describes the driver's whole table: 21 commands, every one but the five allowed is never-send, and F400 (the
  USB switch) is named.
- **Docs:**
  - SAFETY: §1 when a panic reboots; §2 which way back covers which brick; C1 (kobs-ng's O_RDWR open); §4; §5;
  - BRINGUP: §0, nothing else in the flashing stick's root, and the LDLB rewrite after copy #0;
  - BRINGUP §3: a report stick of 1 GB or more, never an update file on it, and pull it if the unit restarts or
    freezes;
  - BRINGUP §4, and §5 with the first-boot rules for H;
  - RELEASES.
- **The older v2 bundle:** its BRINGUP predates the restructure and names a player image as the next flash after the
  gate. Don't use it.
- **Mutation testing:** the decode, its parser and the new gate rules were mutated 28 times. Each mutation made
  `test_report_check.py` fail.

## 8. Left as they are, and why
- **v2 itself.** No review found a brick path in it. Changing it now would mean clearing it again. The candidates for a
  v2.1, which would need its own clearing:
  - the logger's should-fixes:
    - skip a stick that holds an update file;
    - guard against a crash loop;
    - put a timeout around `kobs-ng extract`, which loops forever if an LDLB points past the end of mtd0;
  - the reads G would need: HW_RTC_SECONDS, HW_POWER_BATTMONITOR, HW_OCOTP_LOCK, ROM3–7 and a boot-ROM dump.

  BRINGUP's rules now cover the first two should-fixes. The third would stall the report, and the gate then fails
  safe.
- **Stock behaviours, recorded and not ours to change:**
  - the stock app erases mtd1 when its settings file won't open: lost settings, not a brick;
  - the kernel's NAND driver rewrites the first NCB search area at boot when it finds no stamp there;
  - the updater lists unanchored names.

## 9. The risk register
- **Shown safe:** flashing v2 and running its report by BRINGUP §0–§3; the gate's verdicts on every crafted report;
  the H boot path with no stick, as prototyped. All of it is analysis and emulation, not the unit.
- **Fixed in this round:**
  - the gate's false PASSes;
  - the overclaiming verdict line;
  - the missing UBI writer in R2;
  - the plan that put H behind G instead of behind F;
  - the docs listed in §7.
- **Remaining:**
  - **the write window of every flash, Gemini's included.** Only stable power protects it, and copy #1 and USB
    recovery stay unproven until the report;
  - **a stall of H's checker on the real kernel at its first boot.** With F in place it's recoverable from the
    console;
  - **the unknowns of SAFETY §5.**

## 10. The verify run
`logs/verify_brick_review.txt` is a release run of this tree with every leg required (`MDJ_REAL`, `MDJ_CLEAR=player`).
Its header gives the tree manifest before and after.

Sources: [barebox's notes on the i.MX23/28 ROM](https://lists.infradead.org/pipermail/barebox/2013-April/014059.html);
[NXP thread 324518, PERSISTENT1 = 2 with both images failing](https://community.nxp.com/thread/324518);
[nxp-imx/imx-kobs](https://github.com/nxp-imx/imx-kobs); [Rockbox sbtools](https://github.com/Rockbox/rockbox/tree/master/utils/imxtools/sbtools);
IMX23RM Rev. 1 (Addendum 48 lists the copies) ch. 23, 32 and 35.

# Addendum 50 — the add-on image: harden and debug without opening the case

Sander asked, after Addendum 49 had put the serial header (F) in front of the first player image, whether there was a
way to harden without opening the unit, and whether the LAN route (Addendum 39) was still on the table. This addendum
is the answer, built: the **add-on image**, `mdj_addon.gci`. It also re-points the instrumentation image v2 (§6).

## 1. The problem with a boot-owning player image, restated
A player image replaces the stock keep-alive (`/usr/bin/cdmp_next_checker.sh`) with our wrapper + checker. Its one
remaining failure class is a soft brick: if our checker wedges before it launches anything, the stock app never starts,
the SHIFT+USB updater is unreachable, and the only ways back are our own code or the serial console. That is why
Addendum 49 required F first. Sander prefers not to open the case.

The add-on removes the precondition by removing the failure class's *persistence*: the baked boot path stays stock,
and everything of ours is gated on a marker on a USB stick. Pulling the stick is the off-switch; a power-cycle then
gives a stock unit. No serial console is needed for any state the add-on can get into.

## 2. The design
**The one boot-path change.** `etc/rc.d/rc.local` = the stock rc.local + `firmware/addon/mdj_addon.sh`. That block is
seven lines of code: for `start` (or no argument) it backgrounds, stdio detached, `MDJ_FROM_RCLOCAL=1 /bin/sh
/usr/bin/mdj_checker.sh`. Nothing else. inittab, rcS, `cdmp_next_checker.sh`, `cdmp_next`, the kernel, BusyBox,
kobs-ng and the driver are byte-identical to stock (`gci_members.py --changed-vs` in `verify.sh` §3 proves exactly
which members differ). rcS runs rc.local as a child and ignores its exit code; the block returns at once.

**The checker's add-on mode** (`player/boot/mdj_checker.sh`, every new line behind `[ -n "$FROM_RCLOCAL" ]`):
1. `stock_parity_init` — the same idempotent replay of stock's own device setup the player image does (udevtrigger,
   the driver table in cdmp_next's order, the control nodes). It is needed so the front stick enumerates for the peek
   (the driver's init switches the USB mux to the front socket); the stock app re-does it harmlessly ("File exists",
   as on every stock respawn).
2. `peek_stick` — read-only mounts, as before, now also looking for the **opt-in marker `MDJ_PLAYER`**: any case, file
   or folder, matched *exactly* (SAFETY B3: not `mdj_player.armv5`, `MDJ_PLAYER_OLD`, `MDJ_PLAYER.txt`), and reading
   the first line of an `MDJ_NET` file as the LAN daemon's token. The player-path environment override was renamed
   `MDJ_PLAYER_BIN` so the marker name is unambiguous.
3. **Observe mode** (no `MDJ_PLAYER`, or `MDJ_STOCK` present): start `mdj_netd` if `MDJ_NET` asked for it, start the
   read-only v2 report (`/usr/bin/mdj_report`, the v2 logger's bytes with a shebang, run as `mdj_report start`), log
   "stock keeps the boot", **exit 0**. inittab's once-action then starts the stock keep-alive and the stock app: a
   stock unit with our debug helpers alongside.
4. **Takeover** (`MDJ_PLAYER`, no `MDJ_STOCK`): `takeover_from_stock` stops the stock keep-alive and `cdmp_next`, then
   the script falls through to the player lifecycle it already had — candidates, watchdog, give-up chain, ending in
   `run_stock_forever` (the stock keep-alive loop, verbatim).

**Stopping the stock keep-alive.** It is `/bin/sh /usr/bin/cdmp_next_checker.sh`, whose `comm` is `sh`, so `pidof`
and `killall` can't single it out (they would hit our own checker). It is found by cmdline:
`grep -l cdmp_next_checker /proc/[0-9]*/cmdline`, which matches only it (not `mdj_checker.sh`, and not `cdmp_next`,
a shorter string), then `kill PID`; `cdmp_next` itself by `killall cdmp_next`. The loop runs for up to
`TAKEOVER_WAIT` (20 s, a `timer()` file deadline — no arithmetic on this ash) until, *after it has seen the
keep-alive at least once*, two consecutive passes find nothing to kill — because the keep-alive is an inittab `once`
action that starts a moment *after* rc.local, and before it exists "nothing to kill" only means "not started yet"
(§7, reviewer 1). Once killed it is never respawned by inittab, so the `cdmp_next` it would restart
stays dead. If the deadline passes with something still alive, the player is started anyway with a logged warning:
`/dev/keyb` is single-open, so at worst one of the two exits with EBUSY, our player's `rc 43` path gives up to
`run_stock_forever`, and the stick-pull recovery below holds regardless. Nothing in the loop signals pid 1
(`brick_audit` R4 is unchanged and passes).

**The LAN daemon gets a token** (`player/onbox/mdj_netd.c`, `tools/mdj_net.py`): with `--token-file`/`--token-str`
the shell, log and files services require `AUTH <token>` as their first line and drop the connection otherwise; the
beacon stays open (it carries no secret). The token is the first line of the `MDJ_NET` stick file. **Without a token
the daemon fails closed** (§7, reviewer 3): the shell and the files service refuse, only the beacon and the log serve.
`PUT` is confined to `/tmp/`. The client takes `--token`/`--token-file`; `telnet BOX 7000` then `AUTH <token>` works too.

## 3. The recovery argument, as a chain
- The always-run part (the rc.local block) cannot hold up the boot: backgrounded child of rcS, stdio detached, the
  same construct the v2 logger uses, proven on the box's ash by `test_logger.sh` and now by `test_addon.sh`.
- Nothing the add-on does persists across a power-cycle: no NAND write (`brick_audit` R1–R3, `static_rules_addon`,
  the syscall audit), no RTC persistent bit (R6), no fuse (R6/R7), no reboot (R4). The report runs in RAM; the token
  file is in `/tmp`.
- The hand-over is gated on `MDJ_PLAYER` on an inserted stick, decided after a read-only peek.
- Worst case: takeover kills the stock keep-alive and `cdmp_next`, then our player or the hand-over logic wedges
  before anything usable is up. The unit looks dead. **Pull the stick, power-cycle.** The next boot runs stock
  inittab → stock keep-alive → stock app; our rc.local block runs the checker, which finds no `MDJ_PLAYER`, takes
  observe mode and exits. A stock unit. With the stick *left in*, the same wedge would repeat deterministically — which
  is why BRINGUP §5 says "pull the stick **and** power-cycle", never just one.
- `MDJ_STOCK` on any stick overrides `MDJ_PLAYER` (observe mode), so the stick you reflash from always boots stock.

So the soft-brick class of a boot-owning player image ("our code never starts the stock app") does not exist for the
add-on: the stock boot path is baked and our code is opt-in per boot. The serial header (F) drops from "required
before the first player image" to an optional backstop for the *hard*-brick classes, which this image does not
touch (A1–A6 hold: same bytes as stock outside the initramfs region, every boot-ROM rule, the unit's own updater
accepts it).

## 4. What is built
| piece | file | checked by |
|---|---|---|
| the rc.local block | `firmware/addon/mdj_addon.sh` | `static_rules_addon.py` (canonical seven lines, plain bytes; 13-mutation selftest), `brick_audit.py` (in scope, 3 plants), `test_addon.sh` (9 checks on the box's ash: parses, returns at once, launches the checker once with `MDJ_FROM_RCLOCAL=1`, cwd `/`, stdin `/dev/null`; `stop` launches nothing) |
| the checker's add-on mode | `player/boot/mdj_checker.sh` | `checker_test.sh` scenarios 33–37b under the box's BusyBox (observe with no marker; `MDJ_NET` empty → the daemon fails closed, "NO TOKEN" logged; `MDJ_NET` with a token → `--token-file`; `MDJ_PLAYER`+`MDJ_STOCK` → observe; `MDJ_PLAYER` → takeover of a real running keep-alive and `cdmp_next`, then the player; the same with the keep-alive appearing 4 s late) — 64 checks in all, the 58 of before unchanged |
| the builder | `firmware/build_addon_fw.py` | the shared `initramfs_rebuild` path (stock-only input, fails closed, `write_verified`); refuses any member that would replace a stock file but rc.local; `verify.sh` §3: byte-identical to the recorded hash, members exactly the eight listed, `--changed-vs` stock, boot-ROM rules, `imgverify`, the unit's own `kobs-ng imgverify` |
| the daemon token | `player/onbox/mdj_netd.c`, `tools/mdj_net.py` | `netd_test.py` (every AUTH edge case on files, log and shell; telnet's negotiation; the beacon open; `PUT` confined to `/tmp/` and never through a planted symlink; and, with no token, shell and files refused while beacon and log serve), `netclient_test.py` |

Scope decision: the expanded read-only register measurements that were on the v3 list (a ROM dump through
`regutil`, `HW_RTC_SECONDS` across a timed power-off, `POWER_STS` while buttons are pressed, more OCOTP words) are
**deferred**. They widen the `regutil`/register allowlist — the one surface C3/C4 pin hardest — for exploratory value
the LAN shell now provides interactively (one-argument `regutil` reads by hand, SAFETY E2's rules apply). They can
come back as a tightly scoped read-only v3.1 report with its own review.

## 5. The order of flashes, revised
1. Stock 6.10 if needed (unchanged).
2. Instrumentation v2 — **re-pointed, see §6** — then the `MDJ_DEBUG` report and the gate (unchanged).
3. The add-on image, `mdj_addon.gci`: first with no marker at all (a stock unit; the report folder may be on the
   stick), then `MDJ_NET` with a token (the LAN shell, stock app running), then `MDJ_PLAYER` on a *copy* of the
   rekordbox stick. Anything wrong: pull the stick and power-cycle.
4. F, the serial header, is no longer a precondition for 3. G stays shelved (Addendum 49 §3).

## 6. Why v2 was re-pointed
v2 bakes `mdj_checker.sh` and `checker_wrapper.sh` as non-boot dry-run targets, so its on-box report proves the
box's own ash parses and run-decides the checker *before* any image depends on it (Addendum 40). The checker now has
the add-on mode, and the add-on image runs it — so v2 must bake the *current* checker, or its dry run would validate
a script nobody ships. `build_instrument_fw.py` and the logger are unchanged; only the two dry-run members differ.
Same safety class (stock + a read-only logger + non-boot files), new hash (`docs/RELEASES.md`), the Addendum 49 build
withdrawn. `verify.sh` §3 pins the new hash and rebuilds it byte for byte.

## 7. The independent review
Three reviewers who had not seen the build, each with one scope. All three: **no hard-brick path, no persistent-state
write, no soft brick that needs the serial console; the recovery claim of §3 holds.** Their findings, and what changed:

**Reviewer 1 — the checker's add-on mode and the takeover.** Verdict: the claim holds "for a stronger reason than the
docs state": the stock keep-alive is an independent inittab action, byte-identical to stock, and starts the stock app
whatever our backgrounded checker does unless the checker actively stops it, which only the `MDJ_PLAYER` takeover
does; before that decision the checker opens no single-open device. Even a parse error in the checker leaves a stock
unit. Findings:
1. *Takeover could declare success before the keep-alive had ever started* — "nothing to kill" was taken as "stopped",
   but on a warm boot with the stick already enumerated the once-action may not have fired yet, and nothing re-scanned
   afterwards. Not a brick (single-open devices bound the fight; the stick-pull recovers), low probability on a cold
   boot, but real. **Fixed:** the loop accepts clean passes only once it has seen the keep-alive (`seen_ka`), and a
   new scenario (37b) starts the keep-alive and `cdmp_next` 4 s after the checker; the warning now says which case
   ran out the clock.
2. *A player that hangs before its first heartbeat holds the panel* — the watchdog arms only after a first heartbeat
   (an old build without one is never killed), and the add-on has no wrapper behind the checker (a wrapper would not
   help a hang either). Deliberate, soak-tested policy; the recovery is the stick-pull + power-cycle, now stated in
   SAFETY B3 and BRINGUP §5 instead of the header's "every path ends in the player loop or run_stock_forever".
3. *Observe mode runs the read-only report every boot* — the one dependency of the recovery claim is that the report
   never holds a control device. It never opens one (its static rules allow only `/proc`, `/sys`, `regutil`, kobs-ng
   and `cat /dev/mtd0`), and the cleared v2 image already boots stock with it. Noted in SAFETY E3.
Confirmed: never pid 1 (the grep matches only the literal `cdmp_next_checker`; `killall` matches comm `cdmp_next`);
nothing persists (RAM, `/dev` nodes, the stock-verbatim `program_was_reboot`, the stick's `last_fallback.log`); the
checker is identical with `MDJ_FROM_RCLOCAL` unset (one read site); no BusyBox 1.15 ash violation in the new lines.

**Reviewer 2 — the dispatcher, the builder, the static rules.** Verdict: nothing shippable-and-dangerous; "only
rc.local changes + fails closed" holds. Tried and caught: multi-line quotes, `\`-continuation, `$( )`, backticks,
heredocs, a second `&` job, the guard dropped, the detach dropped, a redirect to `/dev/mtd0`, `kill -9 1`,
semicolon-joined lines. Findings:
1. *LOW: the rules were blind to CR and exotic whitespace.* A CRLF-saved block passed every rule (Python's text mode
   hides `\r\n`) and on the box's ash fails to parse — an inert add-on and a stock unit (fail-safe), but
   `build_addon_fw.py` alone would have built it. **Fixed:** the rules read the bytes and refuse `\r`, `\v`, `\f`
   and anything non-ASCII; the selftest plants a CRLF copy (13 mutations now).
2. *INFO: the "only rc.local changes" claim was enforced by `verify.sh`, not by the builder* (its member list is
   hard-coded; `member_problems()` lets any stock regular file be replaced). **Fixed:** the builder refuses any member
   that would replace a stock file other than rc.local; SAFETY A5 names both enforcement points.
3. *INFO: stale docs* (`initramfs_rebuild.py` named two callers; A5 lacked the add-on class). Fixed.
4. *INFO: the forbidden-word scan needed surrounding spaces* (a line-initial `mount` slipped it; `canon` caught it
   anyway). **Fixed:** bare words are matched as words, paths as substrings.

**Reviewer 3 — the daemon's token and the bright lines across every touched file.** Verdict: the invariants hold (no
NAND write, no fuse/OTP, no RTC persistent bit, no reboot, no signal to pid 1 in any of the four files); no auth
bypass (`fork`, then the gate before any service; a full compare; bounded `read_line`; a failed auth never spawns a
pty). Findings, none brick-class:
1. *An empty or folder `MDJ_NET` silently gave an unauthenticated root shell and root PUT on the LAN* — the easiest
   way to enable the feature was the way that disabled its protection, and the only warning was a line in a RAM log.
   **Fixed, fail closed:** without a token the shell and the files service refuse every connection with an ERR line;
   the beacon and the log stream still serve (so the box can be found and can say why). The checker's log line says
   "NO TOKEN"; `mdj_net.py` documents it.
2. *The "a token is required" log line could be false* (it keyed on the token variable, not on what was passed).
   **Fixed:** keyed on `$tokarg`.
3. *A telnet client could not authenticate* (its option negotiation precedes the typed line). **Fixed:** leading IAC
   triplets are skipped before the `AUTH` line; tested with a telnet-style prefix.
4. *Token normalization differed between the box and the PC.* **Fixed:** both trim surrounding whitespace; the
   limit (255 bytes) is documented.
5. *Test gaps* (the log service's AUTH, an empty value, an overlong line). **Fixed:** all in `netd_test.py`, plus
   the full-compare case and PUT confinement.
6. *A wrong comment* ("constant-ish compare"). Fixed.
7. *The files service's `PUT` was a root arbitrary-path write, as brick-capable as the shell.* **Fixed:** `PUT` is
   confined to `/tmp/`, refuses `..`, creates its temp file fresh with `O_EXCL|O_NOFOLLOW` (a planted symlink is
   never followed; tested). `GET`/`LS` stay unrestricted reads.

What the review did not change: the design, the one boot-path change, the takeover's targets, the recovery.

## 8. The verify run
`logs/verify_addon.txt` is a release run of this tree with every leg required (`MDJ_REAL`, `MDJ_CLEAR=player`): 0
failures, 0 skips. Its header gives the tree manifest before and after. The images it pins: v2 `ee97e38a…`, the add-on
`eff505b3…` (both rebuilt byte for byte; `docs/RELEASES.md`).

# Addendum 51 — the MDJ-900 pass: four buttons, one period, a self-tuning buffer

Sander is buying a pair of MDJ-900 (the decision and the alternatives — second-hand CDJ-2000s with the rafttone mod — are
in the conversation, not here; the project's position is unchanged: the add-on image, stock owns the boot). This pass
prepares the player for that unit and fixes two things that reading the code with the bring-up in mind turned up. Only
the player changed; the checker, the add-on dispatcher, the logger and the images' boot path are byte-identical to
Addendum 50, so **v2 keeps its hash and only the add-on image's hash moved** (`docs/RELEASES.md`).

## 1. Every MDJ has four hot cue buttons
The pad table assumed eight pads on the "8-inch family" (900/1000) and four on the 500/600. The panels say otherwise:
HOT CUE 1–4 on every model (Gemini's MDJ-900 sheet: "up to 4 hot cues per track"; the MDJ-600 and MDJ-1000 control
maps list four buttons, SHIFT+button = delete). On a 900 the old table would have drawn eight pads and reached A–D only.
`mdj_unit_pads()` now returns 4 for every unit type (an unknown type too).

The eight rekordbox cues stay — they are in the library, on the waveform, in the write-back — and the four buttons drive
a **bank**: `app_pad_logical()` maps physical button i to cue `bank*4+i`. The bank flips on a **bare SHIFT tap**: SHIFT
pressed and released within 600 ms with nothing else used meanwhile (`shift_used` is set by any key going down, the
browse encoder, or EJECT — so SHIFT+anything, including the SHIFT+EJECT hatch, is never a flip), and armed like the
hatch: only after a record has shown SHIFT released, so a zero-filled or stuck record at start cannot flip it. The screen draws all
eight pads, the live four at full colour over a white underline, the other four dimmed, with a toast ("HOT CUES E-H");
each button's LED shows the cue it drives now (`app_leds` goes through the same mapping). `hotcue_bank=0` turns it off
(four cues; a SHIFT tap does nothing). The sim's `HOT n` event is the physical button through the bank (so the MDJ-500
check "HOT 5 ignored, this unit has 4 pads" still holds on every unit), `BANK` is the direct flip, and `BUTTONS` drives
the real SHIFT/EJECT records — `tests/testdata/sim_bank.txt` runs the whole story as an MDJ-900 on the real stick layout
(`verify.sh` §6), and a §5 check asserts that none of the hatch sessions flipped the bank while a 120 ms tap does and a
2 s hold does not. The bit map of the buttons themselves is still "confirm on the unit" (`mdj_input_test`, `MDJ_KEYMAP.txt`).

## 2. The audio thread rendered 90 ms ahead
Reading the device audio thread with the question "how long from a button to the DAC?" in mind: it filled a 4096-frame
ring whenever there was room and pumped one period from the ring to ALSA. The ring was filled and drained by the same
thread, so it protected nothing and simply queued 81–93 ms of rendered audio *in front of* the 46 ms ALSA buffer: a cue
press could take 120–140 ms to be heard — worse than the stock app's 60 ms buffer, and the sim could not show it (no
real time under QEMU; the sessions check what comes out, not when). What the ring did do was absorb the UI's redraws,
which held the deck lock for the whole frame.

Now: the audio thread renders **one period under the lock and writes it**; the blocking write paces it and keeps the
buffer full, so the latency is the buffer, `audio_period` × `audio_periods` frames, both settings (default **256 × 4 ≈
23 ms**; 46 ms before, plus the ring). The UI draws from a **snapshot** of the deck taken under the lock (`app_draw`:
a 40 KB copy at 25 fps), so a redraw never holds the audio thread. `mlockall(MCL_CURRENT|MCL_FUTURE)` after the device
opens (best effort, logged). The sim path is untouched and renders bit-identically (the self-check sessions pass
unchanged; the one sim change is that `HOT` now also refreshes the pre-roll caches, as the device path always did).

## 3. The buffer tunes itself
`audio_tune=1` (default): an xrun **while the outputs are live** (not during the settle signal or the 0.3 s warm-up)
is handed from the audio thread to the main loop (`au_xrun_live`), which steps `audio_periods` up by one, saves it to
the settings file and asks the audio thread (`au_periods_want`) to reopen the PCM — `mdj_alsa_reopen`: DROP, close,
open with the new geometry, or the old one again if the driver refuses, muted and live again after 0.3 s of clean
output — at most once per 10 s and up to 8 periods (a unit that needs more raises `audio_period` by hand). The unit
converges on the smallest buffer that survives its own worst case; the shipped default is a starting point, not a claim.
`mdj_player --audio PERIOD:PERIODS[:REWIND]` runs one geometry for one run (self-tuning off, nothing saved) for the
bring-up over the LAN.

## 4. Rewind on jumps (behind a setting, default off)
Absolute relocations — hot cue, cue return/stutter, memory call, reloop, beat jump, search, the slip return — all go
through `mdj_deck_seek` (or `mdj_slip_exit`), which now bumps `deck->jump_gen`. With `audio_rewind=1`, the audio thread,
having rendered the first period after a jump, asks ALSA how much is queued (`HWSYNC` + `DELAY`; not `STATUS`, whose
struct carries timespecs and therefore a toolchain-dependent ioctl number) and **rewinds** everything beyond a
1.5-period margin (`SNDRV_PCM_IOCTL_REWIND`, present in 2.6.31) before writing: the jump is heard after the margin (≈ 9 ms
at 256) instead of after the buffer; the queue then refills on its own. Rewind is deliberately limited to absolute
jumps: a pause, a platter grab or a loop-in at "now" would need the deck's position moved back by the rewound amount
before the action, which is bookkeeping across every loop/slip/brake state and not something to ship untested; those
events ride on the (now small) buffer. Whether the mxs DMA driver honours the rewind cleanly is the one thing only the
unit can answer — hence default off, and BRINGUP §6a step 4.

## 5. The latency probe
The main loop stamps every transport key as it goes down (`ev_t_us`, `ev_seq`, the key); the audio thread, on the first
period rendered after a stamp, reads the queue depth after its write and logs `latency: HOT1 -> DAC 11.3 ms (queued 384
fr, rewound 1280 fr)` at most once a second, and at exit `latency: N timed events: min/avg/max, rewinds, xruns`. No
phone, no camera: the number the report and `mdj_net.py log` show is the number.

## 6. What this pass does not claim
Nothing here has run on an MDJ. The hardware floors — the platter encoder's resolution, the touch sensor's own response,
the kernel's scheduling jitter under USB storage interrupts, whether the DMA driver rewinds — are measured in the first
week (BRINGUP §6a). Worst case, the self-tuning ends at 8 × 256 (46 ms, the old buffer without the old ring) and rewind
stays off: still better than before this pass, and the probe says by how much.

## 7. The independent review
One reviewer, the diff against the Addendum 50 release plus the changed files in full, with the host and ARM builds and the
sims run from a scratch copy. Verdict: **nothing brick-class** — the diff adds only ALSA ioctls, `mlockall` and user-space
state; nothing under `firmware/` or `player/boot/` moved; the hatch runs before and independently of the bank code and
still exits 42 with `--unit 0x05`. Confirmed right: every `app_draw` caller is lock-free; the event stamps are taken under
the lock from a read that never sleeps; 33 keys saved = 33 parsed; the pad row stays inside 480×272; the sim audio is
bit-identical to the previous release on every session; DELAY works in PREPARED on 2.6.31 and a REWIND only moves the
application pointer, so it cannot stop the stream. Findings, all fixed before the image was built:
1. *The self-tuning stepped from the settings value, not from the geometry the PCM really runs with* — a stick inserted
   later carrying another `audio_periods` could shrink the live buffer, skip the cap, or step a rounded-up buffer again;
   and `--audio` was undone by the next settings load. **Fixed:** the audio thread publishes `au_periods_now`, the main
   loop steps from it and saves that; `--audio` is re-applied after every settings load.
2. *The rewind margin ignored a self-tuned buffer* (a buffer that had to grow lost its slack on every jump). **Fixed:**
   margin = max(1.5 periods, periods−2 periods). Noted, not fixable from user space: DELAY includes any FIFO delay the
   driver reports, which the kernel's clamp would take out of the margin — one more reason rewind ships off.
3. *The DAC fix was not re-sent after a reopen.* **Fixed:** sent after every successful reopen, as after the open at start.
4. *The `__atomic` read-modify-write lowered to the non-atomic `__sync_*` helpers of `atomics.c` on the ARMv5 build*
   (harmless here — one lost xrun report at worst — but not what the code claimed). **Fixed:** single-writer words
   only: the audio thread counts (`au_xrun_seq`) and publishes (`au_periods_now`), the main loop remembers and asks
   (`au_periods_want`); the generated ARM code has no `__sync` call left.
5. *The SHIFT tap had no arming and no minimum hold*: a SHIFT already down at the first record, or a one-record glitch
   on the SHIFT line, flipped the bank. **Fixed:** armed only after SHIFT has been seen released (like the hatch), and a
   tap is 30–600 ms; the gate tries a 4 ms glitch, an unarmed tap and the real hatch session with `--unit 0x05`.
6. *The latency probe under-reported by the input-poll gap* (the stamp is the read, which can follow a redraw). **Fixed:**
   the gap is stamped with the event and printed with each line and in the summary.
Smaller points, also fixed: the §5 "none of the hatch sessions flipped the bank" check was vacuous (those sessions ran as
an 8-pad host sim where the bank is off) → the hatch session is re-run as an MDJ-900 inside the check; the slip return
is no longer a rewound jump (the shadow runs in rendered time, a rewind would land it early); the digital-out mirror is
rewound with the main output; `mdj_alsa_reopen` keeps the old geometry on record across a double failure; the open's
tolerance can no longer yield a 1-period buffer; `app_pad_logical` is bounded by `MDJ_HOTCUES`; the never-opened mirror
is fd −1 rather than fd 0; the deck lock is a priority-inheritance mutex; the sim frees the UI snapshot (LeakSanitizer).
Noted and left: pause / platter grab / loop-in still ride on the buffer by design (§4); `mlockall` assumes root, which
the checker guarantees.

## 8. Files, image, verify run
`player/src/mdj_player.c` (bank, snapshot, audio thread, self-tuning, probe, `--audio`), `mdj_audio.h` (`mdj_alsa_write`,
`mdj_alsa_queued`, `mdj_alsa_rewind`, `mdj_alsa_reopen`, `mdj_mirror_rewind`), `mdj_settings.h` (five keys: 33 in the file
now), `mdj_ui.h` (the pad row with a bank), `mdj_deck.h` (`jump_gen`), `mdj_jog.h` (`mdj_unit_pads`),
`tests/testdata/sim_bank.txt`, `verify.sh` (two bank checks, the key count), `docs/BRINGUP.md` (MDJ-900 first, §6a: the
pair, the latency session), `docs/HARDWARE-ABI.md`, the READMEs, `docs/RELEASES.md`, `docs/SAFETY.md` (status line).
The brick audit's list of ioctl requests the on-unit code may name grew by the four PCM stream requests this pass uses (`HWSYNC`, `DELAY`, `REWIND`, `DROP`; `firmware/brick_audit.py`) — it flagged them first, as it should, and still flags any request outside the list.
The add-on image rebuilt from this tree is `mdj_addon.gci` sha256 `9e97119b…4a7b` (11,672,096 bytes; the Addendum 50
build `eff505b3…` is WITHDRAWN); v2 is unchanged at `ee97e38a…`. `logs/verify_addon.txt` is the release run of this
tree (run #5, every leg required: `MDJ_REAL`, `MDJ_CLEAR=player`).

# Addendum 52 — scratch, measured: position tracking, anti-aliasing banks, SLIP PAUSE

The part of the scratch work that does not need the unit (Addendum 51 §6 left the rest to the first week with it). Only
the player changed again; v2 keeps its hash, the add-on image's moved (`docs/RELEASES.md`).

## 1. A harness before a change
`player/tests/scratch_test.c` simulates the platter the way the unit delivers it: the hand's angle becomes an integer
tick count (`floor(theta x ticks_per_rev)`), every 2 ms poll hands the deck the tick delta since the last one, and the
deck renders in the device's 256-frame blocks. Per block the achieved rate (from the clock) is compared with the hand's
true velocity. Profiles: a slow steady drag at 0.25x and 0.10x (rate **jitter** and **bias** over the steady part, and
the **coherence** of a 1 kHz tone rendered through it: how much of the output a single steady sinusoid explains over
0.8 s — a comparative pin, not a warble power; a random walk of the tone's phase breaks the fit, so it goes negative at
coarse encoders), a 3 Hz baby scratch of ±0.08 rev (**lag** by cross-correlation, **drift** of the audio against the hand
after the hand stops; both at the 5.8 ms block resolution), a release. Both scratch models, encoder resolutions 256..4096
ticks/rev. The real resolution — one turn of the platter under `mdj_input_test` — picks the row that applies.

What it showed about the velocity model (ticks per poll, light IIR), on a 2048-tick platter at a 0.25x drag: 14 %
jitter — exactly the warble Addendum 51 predicted — and 5 ms of drift after two seconds of baby scratch (37 ms at 256
ticks/rev). A first position tracker with a plain error term was *worse* (17 %): every quantized tick is a step in the
reference, and a fast correction turns each step into a kick. The harness said so before anything shipped.

## 2. The position-tracking scratch model (`scratch_model=1`, the new default)
In ticks since the grab: the encoder's integer `count` (the truth lies in [count, count+1)); a continuous **estimate**
that runs on at the current velocity between polls and is clamped into that interval, so it is smooth and never more
than one tick from the truth; a **velocity** averaged over the last ~`sc_window` (16) ticks — a window in ticks, not in
time, so slow movement gets the long average it needs and fast movement a short one, within 4..60 ms; the audio's
progress since the grab in ticks (one revolution = 1.8 s at 1x); and the command `velocity + (estimate − audio) /
sc_corr_us` (20 ms). The estimate starts AT the audio on the grab (a CDJ stops dead under the hand; a mid-interval start
crept half a tick). Under this model a scratch follows the hand 1:1 whatever the tempo fader says, as on vinyl — the
hand's speed *is* the rate, so a deck at WIDE −100 % still scratches; the velocity model multiplied by the pitch.

What counts as hand movement and what does not (the review's findings, §6): a relocation under the hand (a hot cue
pressed while scratching: `jump_gen`) **re-anchors** — estimate at the audio, this poll's ticks counted from there. A
**loop wrap** and the **slip return** move the clock but not the hand: the anchor moves with them, so the audio's
progress stays continuous and a scratch inside a 1-beat loop, or a slip hot cue released under the hand, carries on
instead of chasing the jump (before the review a loop shorter than half a revolution spun at 16x under the hand).
**DIRECTION REV** inverts the audio's progress (the hand drives the clock backwards; without it the loop ran away). When
the render **could not move the clock** under the hand — a window miss, the end of the track, the hold at the start — the
controller starts over at the next poll rather than catching up on audio that never played (the velocity average keeps
running through it, so a hand that turns round is followed at once). An error above half a revolution from any other
cause re-anchors too.

The table (defaults; jitter/bias at the 0.25x drag, lag and drift from the baby scratch; identical on the host, as a
32-bit binary and under qemu-arm):

| ticks/rev | velocity model: jitter / bias / lag / drift | position tracking: jitter / bias / lag / drift |
|---|---|---|
| 256 | 101 % / −2.8 % / 5.8 ms / −37 ms | 16.4 % / −0.3 % / 5.8 ms / 0.2 ms |
| 512 | 55 % / −1.4 % / 5.8 ms / −0.8 ms | 8.8 % / −0.1 % / 5.8 ms / 0.2 ms |
| 1024 | 28.6 % / 0.0 % / 5.8 ms / −5.0 ms | 5.0 % / 0.1 % / 5.8 ms / 0.2 ms |
| 2048 | 14.2 % / 0.8 % / 5.8 ms / −5.0 ms | 3.8 % / 0.0 % / 0.0 ms / 0.1 ms |
| 4096 | 7.3 % / 0.7 % / 5.8 ms / −3.4 ms | 3.5 % / 0.0 % / 0.0 ms / 0.1 ms |

(Lag is measured at the block resolution of 5.8 ms.) A longer window or a slower pull trade jitter for lag — the
harness's `SC_K` / `SC_TAUMAX` / `SC_CORR` sweep them, and the settings `scratch_window` / `scratch_corr_ms` carry the
choice to the unit. Both models still stop dead under a still hand, rewind backwards and resume at 1.0x on release
(`scratch_test` [4], `deck_test` [8]); the velocity model's calibration check in `deck_test` names its model, and
`deck_test` [8] now holds the structural cases: REV under the hand, a 1/4-beat loop under the hand, a slip hot cue
released under the hand, the fader at −100 %, a pull back past the start and the turn forward.

## 3. Anti-aliasing above 1.25x
`gen/mksinc.py` now emits four more Kaiser(7) 16-tap banks at cutoffs 1/3, 1/4, 1/6, 1/8 fs; `mdj_clock_render` picks one
once per call from |rate|: the full-band interpolator up to 1.25x (at +8 % only content above 20.4 kHz would fold back,
and the top octave is worth more), then the banks for ≤ 1.5x, ≤ 2x, ≤ 3x, above. A bank is left again only 2 % below the
rate that brought it in, so a pitch or a nudge sitting on a threshold does not swap filters every block (`resample_test`
[5] walks 1.0 → 1.30 → 1.24 → 1.26 → 1.22 → 2.5x). `resample_test` [5]: a 15 kHz tone read at 2x (it would fold to
14.1 kHz) is 28.6 dB down, an 8 kHz tone at 4x 16.9 dB down, a 5 kHz tone at 2x keeps its level within 0.01 dB, and up
to 1.25x the output is bit-identical to before. Sixteen taps make these gentle filters; they take the worst of a
backspin's fold-back out of the mids, not all of it. Known and accepted: the cutoff moves in steps with the rate, so a
scratch that crosses a threshold changes brightness there — a continuous cutoff would need a filter interpolated per
sample, which this CPU does not have.

## 4. SLIP PAUSE
PLAY/PAUSE with SLIP on: the audible clock stops (through the vinyl brake if one is set) while the shadow runs on
(`slipping`, `slip_paused`); PLAY again lands on the shadow and plays (with the vinyl start if set; pressed during the
brake, it spins up from the speed it had). Meanwhile a hot cue plays from its point and its release goes back to the
silence; a hot *loop* latches and LOOP EXIT goes back to the silence too (the review found that exit landing on the
shadow with the pause still flagged, which swallowed the next PLAY); the platter plays under the hand and goes quiet on
release; SLIP off makes it an ordinary paused deck where it is. The SLIP LED blinks while slipping (any slip state), as
the stock driver's own slip blink did; SLIP shows red on the screen. `tests/testdata/sim_slip.txt` + `tests/slip_check.py`
on the trace: held at the pause point for 2.0 s while the shadow ran on, the hot cue played from before it, PLAY landed
136 frames short of exactly 2.0 s later; `deck_test` [8b] has the hot loop, the exit and the brake cases. The slip return
now also flushes the stretcher, like every other relocation (its tail was audio from before the return).

## 5. Files, keys
`player/src/mdj_deck.h` (the controller, SLIP PAUSE), `mdj_engine.h` (`mdj_sinc_bank_index`, `aa_bank`, `no_aa`),
`mdj_sinc_table.h` + `gen/mksinc.py`, `mdj_settings.h` (three keys: 36 in the file), `mdj_player.c` (settings → deck,
the SLIP LED), `tests/scratch_test.c`, `tests/slip_check.py`, `tests/testdata/sim_slip.txt`, `tests/deck_test.c`,
`tests/resample_test.c`, `verify.sh` (scratch_test on the host, as 32-bit and under qemu; the anti-aliasing and SLIP
PAUSE checks; the key count; the bank-vs-hatch check now also runs the hatch session as an MDJ-900 and a 4 ms SHIFT
glitch, as Addendum 51 §7 said it did), the READMEs, `docs/BRINGUP.md` (the scratch numbers as the first-week step 4),
`docs/RELEASES.md`, `docs/SAFETY.md` (status line).

## 6. The independent review
One reviewer, the diff against the Addendum 51 release plus the changed files in full, with its own builds and
experiments from a scratch copy. Verdict: **nothing brick-class** — the diff adds no file, device, ioctl, signal or
reboot path; the three keys go through the existing atomic settings write on the stick; render and `mdj_jog` run under
the same mutex. Confirmed right: every intermediate of the controller fits int64 for 100..100000 ticks/rev, 44.1/48 kHz,
dt up to 1 s and corr up to 200 ms; alpha < 1 and no division by zero; all 5 × 65 sinc rows sum to exactly 16384 with
Σ|c| ≤ 1.99 (int32-safe); the 1/8 bank is a smooth monotone low-pass; the untouched deck at |rate| ≤ 1.25 is bit-identical
to before and `sim_session.txt` self-checks; 36 keys written = 36 parsed; the verify.sh lines quote and order correctly.
Findings, all fixed before the image was built (each now a `deck_test` check):
1. *DIRECTION REV + scratch ran away* — the clock runs at −command, so the audio moved away from the estimate: positive
   feedback, −16x, re-anchor every half revolution (measured: 1 s of 1x hand → 10 s of audio). **Fixed:** the audio's
   progress is inverted under REV.
2. *A loop shorter than half a revolution spun at 16x under the hand* (every 1-beat loop; 2 beats above ~133 bpm): the wrap
   dropped the audio's progress by the loop length and the pull chased it to the next wrap. **Fixed:** the wrap moves the
   anchor with the clock; the FINDINGS claim that a wrap "re-anchors" was wrong for short loops and is gone.
3. *A slip hot cue released under the hand was dragged back* to the estimate at −16x (the return to the shadow is not a
   `jump_gen` bump). **Fixed:** the slip return moves the anchor too.
4. *`slip_paused` stuck after LOOP EXIT* from a hot loop pressed during a SLIP PAUSE: the deck played on with the flag
   set and the next PLAY/PAUSE did nothing. **Fixed:** LOOP EXIT in a SLIP PAUSE goes back to the silence like a hot cue
   release; landing on the shadow clears the flag in any case.
5. *The pitch floor*: at WIDE −100 % the fader made the rate 0 and the platter could not scratch. **Fixed:** under
   position tracking the hand's speed is written as the rate; the fader does not enter.
6. *A held clock* (window miss) built up error the controller then chased at up to 16x. **Fixed:** a render that could not
   move the clock under the hand re-anchors the controller; with it, the velocity average now runs on every poll under the
   hand, so a hand that turns round at the hold is followed at once.
Smaller points, also taken: ticks-per-frame in Q20 (Q16 lost 0.8 % at 100 ticks/rev); the half-revolution re-anchor keeps
this poll's ticks like the other anchors; the harness frees its decks and calls its tone metric coherence, which is what
it measures; bank hysteresis (§3). Left as they were: the end-of-track stop happens before a negative rate is looked at,
so the hand cannot pull back from the very last frame (older than this pass; noted for the unit); the `dt_us=0` call
clamps the velocity at 16x for one poll (the device path never passes 0).

## 7. Image, verify run
The add-on image rebuilt from this tree is `mdj_addon.gci` sha256 `50dc4e9b…a1af` (11,672,096 bytes; the Addendum 50
boot path, every member but the player identical to the Addendum 51 build); `mdj_instrument_v2.gci` is unchanged
(`ee97e38a…`). `logs/verify_addon.txt` is run #6: the release run (`MDJ_REAL`, `MDJ_CLEAR=player`, no `MDJ_DEV`) with
every leg required, 0 failures, 0 skips. Full hash: `50dc4e9b78e6cb74022d530a6289b4a9aa98e61107a1bb399d383281bc69a1af`.
The first attempt of this run stopped at one check: UBSan on `deck_test` flagged a left shift of a negative tick count in
the controller (the new REV and pull-back cases drive the count negative; a shift of a negative value is undefined in C).
The shifts on signed values are products now; the ARM binary is byte-identical, so the image hash did not change.

# Addendum 53 — the pro features: BEAT SYNC / MASTER, LINK, KEY SHIFT / KEY SYNC, active loops, cue names, the countdown

Asked which features of the pro players the MDJs lack and can have now, Sander chose all four candidates: BEAT SYNC with a
MASTER between two units, playing from the other unit's stick ("LINK"), KEY SHIFT / KEY SYNC, and rekordbox's active loops
with memory-cue names and a beat countdown. All of it is software on hardware the units have (the LINK port, the existing
resampler and stretcher), so it is built and proven in the sim; what only the units can answer is listed in §6. Only the
player changed again; v2 keeps its hash, the add-on image's moved (`docs/RELEASES.md`).

## 1. Active loops, memory-cue names, the beat countdown
rekordbox marks a memory loop *active* in the PCPT entry's status word (4; 0 on everything else it writes — every entry on
Sander's three exports is 0, so the flag is pinned by a synthetic rewrite in `cues_test`). The player now reads that word,
keeps it through the PCO2 override (PCO2 has no such field) and writes it back untouched. The deck engages an active loop
when the playhead **crosses** its in-point playing forward and free — not after a seek onto it (a relocation is not a
crossing), not under the hand, not in reverse, not again after LOOP EXIT until the playhead has come back before it; with
SLIP on the loop slips. Memory cues carry their rekordbox comment as a name, drawn beside the marker (an active loop gets a
double triangle), and `NEXT CUE bars.beats` counts down to the next memory point at the grid's local tempo, amber inside
the last bar. `deck_test` [8c] has the rules; `ui_test MEMDEMO=1` renders a named active loop and a named cue ahead.

## 2. BEAT SYNC / MASTER (`mdj_sync.h`)
The logic has no sockets in it. Each player sends a 72-byte beacon ten times a second and on every change: who it is,
playing or not, MASTER or synced, its effective tempo (local grid BPM × pitch), how long ago its last beat boundary was,
the beat number, its key and key shift, and two election words. A follower places the master's last beat on its own clock
(the beacon's age, minus the one-way delay the ping/pong measured), and from that:
- **tempo**: pitch = master tempo / our local grid BPM, clamped to the tempo range (out of range it parks at the bound and
  SYNC blinks, as a CDJ's BPM display flashes);
- **phase**: our beat phase at the **DAC** — the clock position minus the stretcher's look-ahead (~50 ms with keylock or a
  key shift) minus the output buffer — against the master's, wrapped to the nearest half beat (beats, not bars: BEAT SYNC).
  While playing, the error is taken out by a bounded tempo offset: the full bound beyond 0.05 beat and proportional inside
  it, 8 % right after SYNC (half a beat is caught in ~3 s at 128 BPM), 1.5 % once in, a 1 ms dead band. **PLAY on a synced
  deck starts in phase**: the playhead moves by the error — under half a beat — at the moment playback starts, where a skip
  is not heard; the move counts from the heard position (the seek restarts the stretcher, so after it the clock is what
  is heard). Both sides compute the DAC position the same way, so two units whose buffers self-tuned to different sizes
  still line up. A master that starts playing again is followed at the 1.5 % hold rate, not caught at 8 %: the follower
  is most likely on air, and a CUE preview on the paused master must not swing its tempo (§8, second review F); half a
  beat then takes ~15 s, and SYNC off and on catches at once.
- **MASTER**: the MASTER button (or SHIFT+SYNC) takes it with the next sequence number; two presses at once settle by
  sequence, then the lower id. SYNC with no master anywhere elects the peer it hears (a playing one first), which takes it.
  When the master's track ends, is unloaded or replaced, or the master falls silent for 3 s, a synced deck that is playing
  takes master (the CDJ rule); a paused master keeps it. A deck that takes master keeps the tempo it plays at — from a
  synced state (that handover, or MASTER pressed while synced) and with a takeover still armed after SYNC off alike — and
  its fader takes over once moved through it. When both decks press SYNC with nobody master, they ask each other and only
  the lower id takes it: the other stays synced (a deck whose SYNC is on and that is asking someone itself takes it only
  with the lower id; one that asks nobody takes it). A deck that loses master later — the other DJ presses MASTER — stays
  free at its tempo: a deck on air never steps because another DJ took the reference (SYNC follows, if the DJ wants it).
  Only a deck that was just elected with its SYNC on and loses the simultaneous tie — a ring of three units asking each
  other — goes back to SYNC, since its DJ has only just pressed it.
- **the fader**: parked while there is a master to follow — never when SYNC is on with nobody to follow — and after SYNC
  off the pitch stays where the sync left it until the fader passes through that value (tempo takeover); parked beyond a
  tempo range narrowed since, the fader's end of travel takes over (a step to the range's end, rather than a dead fader).

`sync_test` runs two simulated players exchanging beacons with 0.5–1 ms of delay: 0.27 beat off at SYNC, 0.002 beat after
4.4 s, the correction inside 0.950–1.032× around the 1.0323× target, held within 0.004 beat over 14 s; 0.9 beat ahead reads
as 0.1 behind; the takeover, both handovers (the new master keeps 1.0323×, not its fader's 1.0000×), MASTER or an election
with the takeover armed, the election tie, a master that starts again 0.33 beat off (the follower never leaves the hold
band, locked again after 11 s; a 1 s CUE preview on the paused master moves it 1.5 % at most), both decks pressing SYNC at
once and a one-sided request, the range bound and a range narrowed under a takeover, a peer without a grid, SYNC with
nobody to follow; and three units ([11]): SYNC pressed on all of them with the requests in a ring — both orders of ids,
the beacons of a step crossing on the wire — ends with one master and two locked followers, and a request to a deck that
went silent is dropped after 3 s; [12]: a deck that loses master to a MASTER press on the other deck stays free at its
tempo (following, it would have stepped from 1.0323× to 0.8903×). In the player, `sim_sync.txt` drives [track A's title] (122 BPM, Fm) against a simulated
128 BPM master (PEER events are its beacons): 0.45 beat off at SYNC while playing, **locked after 3.5 s**, then
|err| ≤ 0.0012 beat at 1.0492× (128/122); paused for 0.5 s and played again, it **started in phase** (moved 0.059 beat);
KEY SYNC +4; paused and played again with the key shift on, it moved 0.167 beat and was 0.001 beat off after (0.078 off
when the move counted from the clock position); the fader at +3 % ignored while synced, taken over at exactly +6.00 % after
SYNC off; MASTER; a key shift by hand; MASTER released, SYNC again (locked 1.4 s later); then the master's track ends: this
deck **takes master at 1.0492×** with its fader at +6 %, the fader to +7 % leaves it there, through it to +4 % takes over
(exactly 1.0400×); MASTER released, SYNC on the master's next track; the master pauses and starts again 0.48 beat off: the
follower's tempo stays within 1.5 %; SYNC off, then MASTER keeps the parked 1.0334× exactly, the fader through it takes
over (exactly +9.00 %); the other player claims master with a newer sequence — this deck is free at exactly the same tempo,
"MASTER MOVED TO THE OTHER PLAYER" — and then asks this deck to be master: master, same tempo, "MASTER (THE OTHER PLAYER
SYNCS TO US)". `sync_check.py` reads the trace and the toasts.

## 3. LINK: the other player's stick (`mdj_link.h`, `mdj_fopen.h`)
The player finds the LINK interface (the lowest `eth*`/`usb*`), brings it UP and, when nothing gave it an address within
3 s, takes 169.254.x.y/16 from its MAC — `SIOC*` ioctls, running-kernel state only (SAFETY D6). Beacons and pings go over
UDP 7010. TCP 7011 is a **read-only file service** over the stick's `Contents/` and `PIONEER/` trees — never its root,
where `MDJ_NET` keeps the LAN shell's token (§8, finding 1): `OPEN path`, `READ off len`, `STAT path`; paths relative to
the stick, no `..` component, judged after `realpath`, regular files only, four connections, 256 KB per read, every reply
written by a deadline (a client that does not read is dropped, the next one served). Every request the client makes has
a deadline too — 1 s plus its bytes at 128 KB/s, inside its reads — so a peer that trickles fails a request in seconds
instead of holding the caller (§8, second review B). Every reader in the
player now opens through `mdj_fopen()`: a path under `/@link/` goes to the other player, as a `FILE*` built with
`fopencookie` around a TCP connection with a 64 KB read-ahead that reconnects once per call and backs off (50 ms, doubling
to 1 s) while the peer refuses. The MP3, WAV/AIFF and FLAC readers, the ANLZ slurps and the artwork loader take it
unchanged. In the browser, MENU steps tracks → playlists → the other player's stick; its `export.pdb` is fetched to RAM
(at most 8 MB: `LINK: LIBRARY TOO BIG` beyond — the parser stops at 4096 tracks, ~6 MB, anyway; all of it or nothing: a
copy cut short by the peer is refused, and a server whose stick fails answers `ERR read`, never an early end), parsed like the stick's
and deleted again — on a worker thread, under `LINK: LOADING LIBRARY...`, so the screen, the input and the heartbeat keep
going; the browser shows it when it is ready, unless the DJ has gone to another screen meanwhile; a later LINK with the
library unchanged on the peer (STAT: same size and mtime) uses the copy.
The browser header says `LINK <name>` in blue, the deck `FROM <name>`. Cues set on a remote track stay in RAM (the other
stick is not ours to write). A LINK drop behaves like a stick pull: the window plays out (up to 40 s), then holds; it
resumes when reads work. A peer counts as gone 3 s after its last beacon; a remote load from one silent that long is
refused (a pulled cable would hold the main loop on a 2-s connect timeout per file), and the browser leaves a library
whose player went silent. AUTO CUE's scan for the first sound (up to 20 s of audio) has a 2.5-s wall-clock budget on the
box for a track over LINK: a remote WAV from a peer pacing every request at 90 % of its deadline loaded in 4.0 s (it took
72.8 s before, past the watchdog's minute); a track on the stick keeps the full scan. Files always come from the player whose library is on screen, and the player a LINK browse
goes to stays the same while it is heard (with two others and no master it would otherwise swap at every beacon). The
library copy is written to a fresh file (`O_EXCL|O_NOFOLLOW` after an unlink), never through a stale one or a planted
link.

`sim_link.txt` serves a copy of the real stick on loopback (`--link-serve`/`--link-peer`), fetches its library (1 MB in
0.05 s on loopback), loads [track B's artist] from it, plays, loops and seeks far, goes back to its own stick and LINKs again (not
fetched a second time): the output is **byte-identical** to the same session on a local stick — also under ASan with
leak checks and under TSan (the file server thread and the library job against the main thread). `link_test` covers the
module on loopback: the beacon codec, two sockets with ping/pong, 1 MB through the `FILE*`, 200 random seeks, a reconnect
after the server restarts, the path rules (`..`, absolute, a symlink out, missing, a directory, `MDJ_NET` and `MDJ/` in
the root, a link inside `Contents/` to `MDJ_NET`; `PIONEER/` and a lower-case `contents/` served), STAT, fetch, the hook,
"no stick", and the backoff (the stick pulled under an open file: 9 connections in a second of the decoder's pace).

`tools/mdj_link_peer.py` lets a laptop on the cable play the other player for the first week, while unit A is still stock:
it lists the players it hears, plays a MASTER from a running beat clock and prints how many ms each synced player's beat
lands after its own, and reads files from a player's stick; the gate cross-checks its codec against the C encoder's bytes
and its file client against the C server.

## 4. KEY SHIFT / KEY SYNC
A shift of n semitones is k = 2^(n/12): the clock resamples by k (pitch and tempo up by k) and the WSOLA stretcher brings
the tempo back — with keylock the clock runs at k and the stretcher at pitch/k; without keylock the fader's pitch stays in
the sound, as on vinyl, so the clock runs at pitch × k and the stretcher at 1/k. Shift 0 with keylock off is the old plain
path. `deck_test` [8d]: 440 Hz at +12 → 880 Hz with exactly 1.000 s of source per second; −12 → 220 Hz; +7 with keylock at
+8 % → 659 Hz (440 × 1.498) at 1.080 s per second. The anti-aliasing banks of Addendum 52 apply to the clock's rate, so a
+12 shift reads through the 1/4 fs bank. KEY SYNC moves our key to the nearest one Camelot-compatible with the master's
*sounding* key (its key plus its shift): the master's key or its neighbours when the modes agree, else its relative; the
header shows the sounding key (`Fm>Am`). Controls: SHIFT+LOOP SIZE −/+ (or `KEY_DOWN=`/`KEY_UP=` in `MDJ_KEYMAP.txt`),
SHIFT+MASTER TEMPO for KEY SYNC. The new keys `MASTER`, `KEY_SYNC`, `KEY_UP`, `KEY_DOWN` are unmapped by default: a
guessed bit could be another button.

## 5. The gate and the safety rules
- `brick_audit.py` R5: the six interface requests (`SIOCGIFHWADDR`, `SIOCGIFFLAGS`, `SIOCSIFFLAGS`, `SIOCSIFADDR`,
  `SIOCSIFNETMASK`, `SIOCSIFBRDADDR`) are the only new ioctl names; R7: `/sys/class/net` is read, never written.
- `syscall_audit.py` now also traces the player's LINK session and `link_test` under qemu: 45 distinct calls, all in
  Linux 2.6.31 — after one finding: `statx` (Linux 4.11), musl's first try for `stat()` on ARM. zig's musl
  (`src/stat/fstatat.c`) tries it only when the kernel's stat struct has narrower times than `time_t`, and on `-ENOSYS`
  calls `fstatat64` (ARM 327, since 2.6.16; `src/internal/syscall.h` maps `SYS_fstatat` to it). The device path already
  `stat()`s at start-up; the LINK server was the first traced path to. It joins `clock_gettime64` in the audit's list of
  musl fallbacks, with that reasoning.
- The words shared between the file server thread and its caller are single-writer relaxed atomics (plain `ldr`/`str` on
  the ARMv5, no read-modify-write); TSan finds nothing in `link_test` or the player's LINK session, with no suppression.
- SAFETY gains D6 (the LINK port: running-kernel state, a read-only service without a token — like Pioneer's LINK, anyone
  on the cable can read the music; `link_share=0` turns the service off).
- The sessions without sync or LINK render exactly as before (`sim_session.txt` byte-identical to the Addendum 52 build).
- Two TSan lines of the gate kept only their last leg's status (`… && S=''; …`): Addendum 53's dropped `link_test`'s,
  Addendum 41's its no-suppression run of the ring. Each leg gates now (§8, finding 6); both legs pass.
- The library parser reads the pdb one page at a time (§8, second review D); `parser_fuzz` now also fails if an export
  that parses to no tracks leaves anything allocated.

## 6. What waits for the unit
That the LINK port comes up under the player without `mdj_netd` (the checker loads `smsc9500` before it starts), that the
LAN9500 takes a direct cable, the stick → cable throughput for streaming (an MP3 needs 40 KB/s, a FLAC ~100 KB/s; the
request deadlines need about 44 KB/s for a 64 KB read, 87 KB/s for the 256 KB reads of ANLZ files and artwork, and
273 KB/s to fetch an 8 MB library inside the 30-s limit — `tools/mdj_link_peer.py get` prints the rate), KEY SHIFT
−12 with MASTER TEMPO on a FLAC as the CPU's hardest case (two source frames rendered per output frame plus the stretcher),
the real phase accuracy between two units (the laptop tool prints it), and the buttons: whether the 900 has a SYNC button —
if not, `SYNC=` goes on BPM TAP, which makes SHIFT+BPM TAP the MASTER. BRINGUP §6a steps 5 and 7.

## 7. Files, keys
`player/src/mdj_sync.h`, `mdj_link.h`, `mdj_fopen.h` (new); `mdj_deck.h` (active loops, names, countdown, key shift, the
heard position), `mdj_cues.h` + `mdj_anlz_write.h` (the status word), `mdj_ui.h` + `mdj_wave.h` (names, countdown, SYNC /
MASTER / KEY / LINK), `mdj_library.h` (the LINK header), `mdj_keyname.h` (tonic, transpose, the key-sync rule),
`mdj_keymap.h` (four keys), `mdj_output.h` (`LED_MASTER`), `mdj_settings.h` (`link_share`: 37 keys), `mdj_library.h` (a
page at a time, nothing kept on no tracks), `mdj_mp3.h`,
`mdj_src.h`, `mdj_art.h` (through `mdj_fopen`), `mdj_player.c` (the sync step, the LINK browse and load, the aligned PLAY,
the sim's `SYNC`/`MASTER`/`PEER`/`KEYSHIFT`/`KEYSYNC`/`LINK`/`UNLINK` events and `--link-serve`/`--link-peer`);
`tests/sync_test.c`, `tests/link_test.c`, `tests/sync_check.py`, `tests/testdata/sim_sync.txt`, `sim_link.txt` (new);
`tests/deck_test.c` [8c] [8d], `tests/cues_test.c`, `tests/ui_test.c`, `tests/parser_fuzz.c`, `tests/syscall_audit.py`; `tools/mdj_link_peer.py`
(new); `firmware/brick_audit.py`; `verify.sh`; the READMEs, `docs/BRINGUP.md`, `docs/HARDWARE-ABI.md`, `docs/SAFETY.md`,
`docs/RELEASES.md`. Removed: `player/-`, a 1.6 MB assembly listing a `-o -` wrote during Addendum 52's work, which that
zip carried by mistake.

## 8. The independent review
A reviewer who had not seen the work read the Addendum 53 diff (2,655 lines) against the Addendum 52 tree, built it and ran
its own experiments. Six findings and three minors, all taken:
1. **The file service served the stick root — including `MDJ_NET`, whose first line is the LAN shell's token (SAFETY E1).**
   Anyone on the LINK cable could read it, and with it get a root shell on a unit that runs `mdj_netd`: brick-capable. The
   service now serves only the `Contents/` and `PIONEER/` trees, judged after `realpath` (a link inside `Contents/` to
   `MDJ_NET` is refused). `link_test` [4] checks `MDJ_NET`, `MDJ/mdj_settings.txt`, that link, `PIONEER/` and a
   lower-case `contents/`; SAFETY D6 says it.
2. **PLAY in phase moved the playhead from the clock position, but the error is measured at the heard one.** With the
   stretcher on (keylock, a key shift) the clock reads ahead of what is heard, so the aligned start landed off by the
   look-ahead and the 1.5 % hold had to walk it in. The move counts from the heard position now: in `sim_sync.txt`,
   paused and played with a key shift on, 0.001 beat off after the start — 0.078 with the old base.
3. **A handover lurched the tempo to the fader.** A synced deck that took master (its master's track ended, or MASTER
   pressed) jumped from the synced pitch to wherever its fader stood — with the fader at +6 % and a 128/122 sync, a 1 %
   jump on the dance floor. Taking master from a synced state keeps the pitch and arms the tempo takeover: `sync_test` [9]
   (both ways in), and the sim's handover keeps 1.0492× with the fader at +6 %.
4. **Opening LINK blocked the main loop** for the STAT, the fetch (up to its 30 s deadline) and the parse: no screen, no
   input, no heartbeat (the checker's watchdog gives up on a player silent for a minute). The library job runs on its own
   thread; the main loop takes the result when it is done; a shutdown asks it to stop, waits for it at most 3 s (the
   hand-over file is already written; it ends with the process if it has not stopped) and removes its RAM copy, and a
   start removes one a killed run left. The sim waits for the thread, so TSan and ASan see the real hand-over.
5. **The client could hammer a peer that refuses**: (a) with the stick pulled on the other unit, the decoder's retries every
   few ms each opened a new connection — it backs off now, 50 ms doubling to 1 s (`link_test`: 9 connections in a second);
   (b) a file size the readers' 32-bit `long` cannot hold was accepted — refused now.
6. **The gate's TSan line for Addendum 53 dropped `link_test`'s status** (`… && S=''; …` keeps only the last leg's). Fixed;
   the Addendum 41 line had the same pattern for its no-suppression leg, fixed too (§5).
Minors: a master that starts playing again was followed at the 1.5 % hold rate (half a beat takes ~15 s) — it is caught
with the 8 % bound now (`sync_test` [5]: 0.16 beat to 0.002 in 4.5 s); which helpers run under the deck lock is said at
each; two format-truncation warnings.

While fixing, three of my own. Both decks pressing SYNC with nobody master asked each other and both took master; the tie
dropped the higher id, which was left neither master nor synced — only the lower id takes it now (`sync_test` [10]). A peer
was declared gone 6 s after its last beacon (3 s to leave the peer table, then 3 more): 3 now. A library with no tracks
kept its tables allocated. A remote load is refused when the player that owns the library has been silent for 3 s, and
files come from that player even if another one is heard meanwhile (with three units the choice could swap at every
beacon; it is sticky now). The library copy goes to a fresh file, never through a planted link (`link_test`). Each new test was
checked against the code before its fix: [5], [9] and [10] fail on the old `mdj_sync.h`, the sim's checks on the old
seek base and the old handover.

**The second review.** A second reviewer, new to the work, read those fixes (850 lines) against the tree the first one saw,
rebuilt them, and wrote a harness that runs the player's own LINK code with a live main loop. It confirmed findings 1, 2,
5 and 6, that the main loop no longer waits on the library (the longest gap 12.5 ms under TSan), and that each new test
fails on the code before its fix. It found six more things; all are taken, each pinned by a test that fails without it:
- **A. The takeover fix was half done** (high). A takeover armed by SYNC off was cleared when the deck then took master —
  MASTER pressed, or elected by the other deck — so the tempo still lurched to the fader (1.0468× to 1.0000× in its
  sim). An armed takeover now stays armed: `sync_test` [9]; in the sim, SYNC off then MASTER keeps 1.0334× exactly.
- **B. The hand-over could hang** (high). `app_shutdown` ended with `fflush(NULL)`, which takes every FILE's lock; the
  library job, or the decoder on a remote track, can sit inside a read of a LINK file. Against a peer that sent a byte
  every 1.5 s, `app_shutdown(42)` never returned — on glibc, on musl and on the ARMv5 build under qemu. Stock would still
  have started: the hand-over file is written first and the checker kills a player whose heartbeat stops for a minute.
  Now only stdout and stderr are flushed, and the reads themselves carry the request's deadline (above): `link_test` [6]
  fails a trickling peer's read in 2.5 s, and its server drops a client that never reads and answers the next one.
- **C. No size cap on the peer's export.pdb** (high): the copy goes to /tmp, which is RAM on the box; the reviewer's
  40 MB pdb was copied whole. Refused beyond 8 MB — on the STAT, on the OPEN and while copying (`link_test` [6]).
- **D. The no-track leak, the stick's twin** (high, older code). Only the remote library's was fixed; the stick's, which the
  main loop retries every second, kept 2.5 MB of locked RAM per try on an export that parses to no tracks — out of memory
  in seconds. `mdj_lib_load` now frees everything itself when it finds no tracks, and the player does not parse an
  unchanged unreadable export again. While there, one more of the same family: the parser mapped the whole pdb, and under
  the player's `mlockall` (Addendum 51) a mapping is read in and locked whole — a 20 MB export would have pinned 20 MB of
  the box, voiding Addendum 34's "reclaimable page cache". It now reads one 4 KB page at a time (a DeviceSQL row and its
  strings live inside their page): the real export parses identically (all 7056 lines of a full dump of the result), as
  do 1184 of 1200 corrupted copies; the other 16 differ only in garbage rows that crossed a page end or came from a looped
  page chain, which the walk now leaves after as many pages as the file has. Parsing takes as long as before.
- **E. The mutual-election rule was not mutual** (medium): it refused any request while synced with the higher id, so a
  deck on air with SYNC on and nobody to follow was later yanked to the other deck's tempo (1.0000× to 0.9375×). Only a
  request from the deck we asked ourselves is settled by id now (`sync_test` [10]).
- **F. The 8 % re-catch when a paused master starts again** (medium, a trade-off; it was the first review's minor): it
  swings the follower — most likely on air — by 8 %, also for a CUE preview on the paused master. Reverted to the 1.5 %
  hold rate (§2): `sync_test` [5] and the sim check that the tempo never leaves the hold band.
Smaller ones, all taken: a name with `..` inside was refused
over LINK — only a `..` component is now; the library job no longer pulls the DJ back to the browser after they left it;
the role changes a beacon makes (elected; master taken by the other deck) are announced where they happen ("MASTER MOVED
TO THE OTHER PLAYER" was never shown); the unchanged-library check includes the size; a takeover parked beyond a tempo
range narrowed since gives way at the fader's end of travel; and SAFETY D6 no longer says the main loop never waits on
the network: a remote track load runs on it like a local one, bounded by the request deadlines. Its note that with two
other players the LINK browse could flip between them and loads go to another player than the library's had been fixed
in the meantime (above).

**The third look.** The same reviewer then checked those fixes: all confirmed — a hand-over during a trickling fetch exits
2.5 s after the call on glibc, musl and the ARMv5 build; the parser dump identical on the real export and on 40 truncated,
padded and sub-page variants; flat memory over repeated mounts of an export with no tracks — and it ran two real players in
one process, beacons over loopback UDP, through 3,300 simulated seconds of ~10,800 random SYNC/MASTER/fader/range/play/load
presses: no two masters for over 1 s, no synced deck without a master for over 2 s, no tempo step over 0.1 % on a role
change, no fader left parked after a full sweep (with A reverted, 27 violations per seed). It found one medium thing and
three small ones, all taken:
- **A partial library was cached** (medium). The server answered a failing `pread` with `DATA 0`, which the client reads
  as the end of the file, and the fetch never compared what it copied with the size the OPEN gave: a peer whose stick
  failed after 600 KB of the 1.1 MB export gave a 369-track library, and the next LINK called it "unchanged since our
  copy". Now the copy is all of it or nothing (`link_test` [6]), and the server answers `ERR read`.
- **The load claim was untrue** (low): at the slowest pace the deadlines allow, AUTO CUE's scan of a silent intro kept a
  remote load on the main loop for 72.8 s. The scan has a 2.5-s budget on the box now: 4.0 s for the same load.
- **A ring of three units** (low): the per-pair election rule let all three take master when each asked the next, and
  the two who lost the tie were left free although their DJs had pressed SYNC. The rule is now "SYNC on and asking
  someone: only with the lower id", a deck that loses the tie of an election it entered with SYNC on goes back to SYNC,
  and a request to a deck that has gone is dropped: `sync_test` [11], each part failing without it. (The first version
  of the second part brought SYNC back on every loss of master — see the fourth look.)
- **A good library thrown away** (low, three units): the job's result was dropped when the player we would browse next
  changed meanwhile; it is kept while its owner is heard.
And two notes, taken into §6 and §2: the link rates the deadlines imply, and that a takeover parked beyond a narrowed
range releases with a step to the range end.

**The fourth look** at those last changes confirmed them — the partial library refused and fetched whole once the peer
recovered, the paced load in 4.0 s, and every one of 5,346 start states of two decks (SYNC, MASTER, a pending request to
the other deck or to one that has gone, track, playing) ending with exactly one master whenever a synced deck could
follow — and found one thing, high: bringing SYNC back on *every* loss of master stepped a deck that is most likely on air.
B, master by handover from 128 BPM, fell from 1.0323× to 0.8903× (−13.8 %) when A's DJ loaded a 120 BPM track and
pressed MASTER; B, master by its button and ridden to +5 %, fell to 0.9497× when A took master back — and the DJ could
neither see SYNC lit on a master nor cancel it. SYNC now comes back only for a deck elected with its SYNC on that loses
the tie within 2 s (the ring of three); any later loss leaves the deck free at its tempo, as before (`sync_test` [12]:
both of the reviewer's scenarios; [11] still settles the rings). Two small ones: the player sim could not reach the
role changes a beacon makes (the PEER event now takes a sequence and a request: `sim_sync.txt` pins both, with their
toasts), and AUTO CUE's budget applied to local sticks too, unmeasured on the box — it now applies to LINK tracks only.
The reviewer confirmed that change on the final tree: both scenarios free with no step, the 5,346-state sweep still
ending with exactly one master, the paced load still 4.0 s, the sim's new ending with its toasts. Two fixes are proven
outside the gate, by the reviewer's harness, because the sim cannot show them: the hand-over's flush (a shutdown during a
trickling fetch exits within 2.5 s) and AUTO CUE's budget (the paced load); its two-player stress run (`duel`) also ran
here on the final sync code: 20 seeds of 600 s, 39,699 random presses, 4,965 role changes, 0 violations.

## 9. Image, verify run
The add-on image rebuilt from this tree is `mdj_addon.gci` sha256 `49075461…28ad` (11,672,096 bytes; the Addendum 50
boot path, every member identical to the Addendum 52 build but the player and `/etc/mdj_build.txt`, which names its hash); `mdj_instrument_v2.gci` is unchanged
(`ee97e38a…`). `logs/verify_addon.txt` is run #7: the release run (`MDJ_REAL`, `MDJ_CLEAR=player`, no `MDJ_DEV`) with
every leg required, 0 failures, 0 skips. Full hash: `49075461e7f81bcf452f295037f8b841a3fdc26e87ad3a0c5a2855830ef928ad`.

# Addendum 54 — CPU and RAM for the real unit, every format measured: three fixes and a rate cap

Sander asked whether the player would actually fit the unit — CPU and RAM — and then how FLAC and the other formats
compare, with a CDJ-compatible Pro DJ Link layer in mind for later. The CPU numbers are exact ARM instruction counts under
qemu-arm (`bench/armcount.sh`, the Addendum 29 method), judged against the ARM926's 360 MHz at one instruction per cycle
and at 1.5× and 2× for memory stalls. The RAM numbers come from the 32-bit build with every page locked, as the device
locks them since Addendum 51 (`--mlock`, new). The CPU fits with room to spare. The RAM fits — but the measurement found
that `mlockall` had turned three worst-case allocations into real RAM, one of which would run the unit out of memory, and
a fourth finding that is a plain bug: hi-res tracks with MASTER TEMPO or KEY SHIFT played too fast. All four are fixed
here. Only the player changed; v2 keeps its hash, the add-on image's moved (`docs/RELEASES.md`).

## 1. CPU, per path
Per second of audio (decode: per second of the track, so ×1.16 at +16 %), the device's default 16-tap sinc:

| path | M instructions/s |
|---|---|
| deck render, plain play (any pitch up to 2×) | 14.8 |
| … MASTER TEMPO at +8 / +16 % | 48.4 / 49.5 |
| … KEY SHIFT +12 / −12, keylock off | 40.0 / 61.7 |
| … MASTER TEMPO + KEY SHIFT +7 / −12 at +16 % | 43.9 / 66.4 |
| … MASTER TEMPO + KEY SHIFT −12 at WIDE +100 % (the corner) | 91.0 |
| MP3 decode: 128 kbps CBR / V0 VBR / 320 CBR / 320 at 48 kHz / 128 mono | 16.4 / 17.6 / 20.5 / 23.0 / 10.1 |
| FLAC 16/44.1: level 0 / 5 / 8; mono | 7.2 / 6.5 / 8.9; 4.7 |
| FLAC 16/48 / 24/44.1 / 24/96 (levels 5–8) / 24/192 (levels 5–8) | 7.5 / 7.5 / 15.6–21.3 / 31.0–41.9 (49.6 on the gate's file) |
| WAV or AIFF: 16-bit / 24-bit / float32 / 24/96 / 24/192 | 1.1 / 1.0 / 2.7 / 2.0 / 4.1 |
| deck screen at 25 fps: RGB / 3-band waveform / the browser | 16.4 / 20.4 / 24.5 (0.66 / 0.82 / 0.98 M a frame) |
| BEAT SYNC (500 Hz controller, 10 beacons/s) | 1.2 |
| LINK file service, both ends, at 128 KB/s | 0.14 |
| export.pdb parse, [the library's size] tracks (once per mount / LINK) | 18.5 M |

The hi-res files carry a −90 dBFS noise floor (a bare upsample would flatter FLAC). FLAC costs a third of an MP3 at CD
quality; 24/96 about one MP3; 24/192 about two. The source rate no longer changes the render (§4).

| situation | render | decode | screen | sync+LINK | total M/s | 1× | 1.5× | 2× |
|---|---|---|---|---|---|---|---|---|
| plain play, MP3, RGB waveform, SYNC | 14.8 | 19.9 | 16.4 | 1.2 | **52** | 15 % | 22 % | 29 % |
| MASTER TEMPO at +8 %, MP3, 3-band, SYNC | 48.4 | 21.5 | 20.4 | 1.2 | **92** | 25 % | 38 % | 51 % |
| MT + KEY SHIFT −12 at +16 %, MP3, browsing, SYNC, serving | 66.4 | 23.1 | 24.5 | 1.3 | **115** | 32 % | 48 % | 64 % |
| the same with a 24/192 FLAC (level 8) | 66.4 | 57.5 | 24.5 | 1.3 | **150** | 42 % | 62 % | 83 % |
| corner: WIDE +100 %, MT + KEY −12, MP3, browsing | 91.0 | 39.9 | 24.5 | 1.3 | **157** | 44 % | 65 % | 87 % |
| corner: the same with a 24/192 FLAC | 91.0 | 99.1 | 24.5 | 1.3 | **216** | 60 % | 90 % | 120 % |

Addendum 29 predicted ~15 % plain and ~25 % with master tempo at 1×: confirmed. Only the corners get tight; the last does
not fit if the real stall factor is near 2× (the decoder, niced, would fall behind and the window run dry; `interp=0` takes
~10 M off the render). Not counted here: the kernel's share (ALSA interrupts, USB reads, the network) — qemu-user counts
user space only — and the real stall factor. Both are the bring-up's `top -d 2` (BRINGUP §5).

## 2. RAM: what `mlockall` changed
Addendum 51 locks every page the player maps (`MCL_CURRENT|MCL_FUTURE`): no page fault in the audio thread, no swap to
lose anyway. But `mlock` makes a writable mapping resident *whole*, so since then an allocation sized for the worst case
costs its full size, not the pages written — Addendum 34's model ("untouched pages cost nothing") stopped being true. Three
such allocations, and one worst case that was not a size:

- **The MP3 frame index** (§3): sized for the file, not the frames — 2.7 MB for a 7-minute 320 kbps track, 24 MB for a
  60-minute mix.
- **Thread stacks** (§3): 8 MiB each.
- **The library arrays**: 2.5 MB for the 4096-track cap, whatever the stick holds; one for our stick, one for the other
  player's, a third while LINK refreshes it. Left as they are (§6).
- **The stretcher at the source's rate** (§4): 1.5 MB at 96 kHz, 3 MB at 192, besides the bug.

Measured, the 32-bit build with `--mlock` (this host's kernel):

| session | Addendum 53 | Addendum 54 |
|---|---|---|
| one 7-min 320 kbps MP3 playing (no library) | 15.7 MB | 13.1 MB |
| one 42-minute 320 kbps MP3 | 29.4 MB | 13.4 MB |
| one 24/192 FLAC | 16.4 MB | 14.1 MB |
| the BEAT SYNC session on the stick ([track A's title], [the library's size]-track library) | 18.3 MB | 15.7 MB |
| the LINK session: our stick in, the other's served, browsed, [track B's artist] streamed | 27.2 MB, peak 35.2 MB | 18.6 MB, peak 18.8 MB |

Per format (one track, MASTER TEMPO on, no library): every 44.1 kHz format 12.9–13.1 MB; 48 kHz and up +0.9 MB (the PCM
window is 60 s at the source rate, capped at 48 kHz: 11.5 MB). A long WAV (60 min) or FLAC (10 min) costs what a 60-s
one does; what does grow with a track is its waveform, legitimately: ~3 MB per hour of track (PWV5 + PWV7 + PWV3 at 150
entries a second).

**The unit's budget.** ~40 MiB left after the kernel and the root filesystem in RAM (Addendum 34), a few MiB of that the
kernel's own: ~35 MiB for the player, to be confirmed by `free` at bring-up. Addendum 54's worst measured session is 18.8 MB,
plus what only the device has: the audio thread's stack (0.26 MB) and, while a LINK library loads, the other player's
export.pdb copied into `/tmp` (RAM: 1.1 MB for [the library's size] tracks, refused above 8 MB, deleted after the parse) — ~20 MB in use, 27
at most: **8–15 MB to spare**. The Addendum 53 build on the unit pins the audio thread's and the LINK file server's 8 MiB
stacks at start-up (§3; sharing is on by default): ~35 MB as soon as a track plays from the stick, ~39 MB while a LINK
library loads — at and over the limit. (The sim's 35.2 MB LINK peak above already holds the server's stack.)

## 3. Two fixes: the MP3 index and the thread stacks
**The MP3 index.** `mdj_mp3_open` walks every frame header and keeps each frame's offset. The array was allocated for the
most frames the file could hold (file/24 entries of 4 bytes: file/6 bytes) and filled to the frames found (2.3 % of it for a
320 kbps file). It now starts at the frames the file says it has — the Xing frame count, else the span divided by the first
frame; a count more than four times that is a damaged tag and ignored — plus an eighth and 1024, doubles if a VBR file
without a count or garbage needs more, and is trimmed to the frames found. The old size stays the bound. What is left grows
with the track, as it must: 4 bytes a frame, 0.55 MB per hour of MP3. `src_test` [mp3 index]: a file whose first frame
(320 kbps) understates its 9213 32-kbps frames grows three times and ends trimmed, every offset right, and a seek to its
very end reads nothing past the array (§9, finding 1); a Xing count of 0x7fffffff sizes nothing; the test files carry
1.8 KB of index instead of 49 KB. The gate loads a 40-minute MP3 (200 copies of the 12-s test file, 59 MB) with every page
locked: within 1 MB of the 12-s one (Addendum 53: +9.8 MB). Every session renders the same audio as before.

**Thread stacks.** zig's linker writes a 16 MiB stack size into the binary's `PT_GNU_STACK`, and musl (`__init_tls.c`)
makes that — capped at 8 MiB — the default stack of every thread created without attributes. All four of the player's
were: the audio thread, the decoder, the LINK file server and its library job. The audio thread and the file server start
*before* the device path's `mlockall`, and `MCL_CURRENT` makes their writable 8 MiB resident on any kernel: 16 MiB of the
unit's RAM for two stacks that use some 20–35 KB (a test program shows it: one idle thread, then `mlockall`: +8.4 MB). A thread
started after it is a `PROT_NONE` mapping made writable, which kernels since 4.2 populate when locked and 2.6.31 does not
(its `mm/mprotect.c` has no populate step and `__mlock_vma_pages_range` skips `PROT_NONE`), so on the unit those two cost
only their touched pages — but `VmLck` counts them whole. New `mdj_thread.h`: `mdj_thread_start()` creates every thread
with an explicit 256 KiB stack; nothing else may call `pthread_create` (the gate greps). Two of the four starts were never
checked; a refused one now fails cleanly (the decoder: the load is undone and says so; the audio thread: exit 43, like no
audio device).

How deep the stacks really go, measured with every stack painted (`tests/stack_paint.h`, the player as compiled for the
unit, under qemu-arm): the sim's main thread, which runs the track load, the decoder and the render together, reaches
47.8 KB in the MP3 session, 53.7 KB in BEAT SYNC with the key shift (the stretcher's 32 KB staging block) and in the LINK
session, and 57.0 KB in the hot-plug session on a FLAC (a dr_flac re-open: a 17 KB frame); the LINK server 20.2 KB, its
library job 2.8 KB. The decoder and audio threads each run a part of the main thread's path. The build before the
review's fixes reached 72.6 / 78.5 / 80.3 / 89.8 KB: its rate check opened the file through a second 33 KB frame stacked on
the load's 36 KB one. 256 KiB is more than twice the worst seen; the gate measures every build and fails at half.

## 4. Hi-res tracks with MASTER TEMPO or KEY SHIFT played too fast
The deck set up its WSOLA stretcher for the *source's* rate (`mdj_deck_init(..., rate)`), but the stretcher is fed by the
clock, whose output is always 44.1 kHz. At 96 kHz its frames and hops came out 2.18× too long: a hop (2880 frames) no
longer fitted the 2048-frame tail buffer `kl_left`, and in the device's 256-frame periods the excess was dropped every hop.
With MASTER TEMPO or KEY SHIFT on, a 88.2 kHz track played 1.14× fast, 96 kHz 1.24×, 192 kHz 2.07× (`deck_test` [19] on the
Addendum 53 deck); the stretcher took 1.5–3 MB of RAM; the render with MASTER TEMPO cost 96.5 M instructions a second at 96 kHz and 318 M
at 192 kHz (the CPU's whole budget; 44.1 kHz: 49.5 M). It now runs at the output rate whatever the source: the same speed,
the same 689 KB and the same cost at every rate (`cpu_bench keylock 1 192000`: 39.0 M, as at 44.1 kHz). 44.1 kHz decks are
unchanged byte for byte.

The heard position BEAT SYNC phases on (Addendum 53) converted the stretcher's look-ahead from output frames to source
frames by the clock's pitch but not by the source/output ratio: a 96 kHz track was phased ~50–70 ms off. With the ratio and
the fix above, a click in a 96 kHz track is heard within 0.5 ms (mean) and 9 ms (worst) of where the deck says, as at
44.1 kHz (3.6 / 9.1 ms) — `deck_test` [19].

## 5. The rate cap
Nothing stopped a file declaring any rate. Above 192 kHz nothing fits this CPU (a 24/192 FLAC already decodes at up to
50 M a second) and rekordbox does not go there; and a rate field of millions — a damaged WAV — wrapped the PCM window's
arithmetic and the clock's base ratio. `MDJ_SRC_MAX_RATE` 192 kHz: `mdj_src_open` refuses more (`MDJ_SRC_ERR_RATE`), and
the player asks the header first (`mdj_src_rate_of`), so a refused file says SAMPLE RATE NOT SUPPORTED and the playing
track stays, as with AAC. `src_test` [rate cap]: 192 and 176.4 kHz play, 384 and 352.8 kHz and a 4 GHz rate field are
refused.

## 6. Room for a CDJ-compatible Pro DJ Link layer
After this addendum, in the heavy realistic case (MASTER TEMPO + KEY SHIFT at +16 % while browsing and serving), 35–50 % of
the CPU is free at a 1.5–2× stall factor, and 8–15 MB of RAM. Pro DJ Link's own traffic — keep-alives, status and beat
packets, a few a second per player (a CDJ-3000's position packets ~30 a second) — is microseconds a packet. Serving a CDJ
the stick (NFS reads, dbserver queries) costs what our LINK server does: ~1 M instructions per MB in user space, an MP3
pulling 40 KB/s, a WAV 176 KB/s, plus menu-query bursts answered from the library already in RAM. A few % of the CPU and
1–4 MB, then 2.5 MB per remote library browsed — that is where RAM would run out first; sizing the library arrays to the
track count instead of the 4096 cap would be the first saving. The kernel's networking cost is not measured; the unit's
`top` gives it.

## 7. The gate and the safety rules
New in `verify.sh`: §5 `deck_test` [19] (four rates × MASTER TEMPO / KEY SHIFT at 1.00 ± 0.01 with the stretcher in, the
stretcher's size, the heard position at 44.1 and 96 kHz) and [20] (the slip return at four rates, with and without MASTER
TEMPO), no `pthread_create` outside `mdj_thread.h`, `src_test` [rate cap] and [mp3 index], `src_test` under ASan+UBSan;
§7 (32-bit, as root) the long-MP3 RAM leg and, with `MDJ_REAL`, the BEAT SYNC session ≤ 17 MB and the LINK session
≤ 21 MB with every page locked; §8 the painted-stack legs under qemu-arm (MP3; with `MDJ_REAL` LINK, BEAT SYNC and the FLAC
hot-plug), each stack under 128 KiB; §9 master tempo at 192 kHz within 5 % of 44.1 kHz, FLAC 24/192 decode ≤ 60 M.
SAFETY D4 is rewritten around the locked footprint. The sim gains `--mlock` and a `RAM label` event; the device's load line
says `locked` when `mlockall` is in force.

## 8. Files
`player/src/mdj_thread.h` (new); `mdj_mp3.h` (the index, the seek to the end), `mdj_deck.h` (the stretcher's rate, the
heard position, the slip shadow and its return),
`mdj_src.h` (the rate cap, `mdj_src_rate_of`), `mdj_link.h` and `mdj_player.c` (every thread through `mdj_thread_start`,
the checked starts, the rate check before the unload, `--mlock`, `RAM`, the `locked` note); `tests/stack_paint.h` (new);
`tests/deck_test.c` [19] [20], `tests/src_test.c`; `tests/boot_harness.sh` (`run_ck`, `dump`) and `tests/checker_test.sh`
([19], [21], [34], [35]), both §10; `bench/cpu_bench.c`
(`keylock SECONDS [RATE]`); `verify.sh`; the READMEs, `docs/BRINGUP.md`, `docs/SAFETY.md`, `docs/RELEASES.md`.

## 9. The independent review
One reviewer, on the diff and the measurements, with its own builds and test programs; the tree untouched during the run.
1. **Blocker — a seek to the very end read one entry past the trimmed MP3 index.** `mdj_mp3_seek` to `total` puts the frame
   at `nframes`, and its warm-up walk read `index[nframes]` — inside the old oversized array, 4 bytes past the trimmed one.
   The player's heap is zig 0.17's own `malloc`, not musl's: a block above 32 KB is a mapping of its own behind an 8-byte
   header, so when `nframes ≡ 1022 (mod 1024)` the array ends on a page and the read faults — on ARM a 9214-frame MP3 with a
   cue past its end (rekordbox cues are not clamped to the track) killed the player in the sim. Fixed: frame `nframes` is
   `data_end`. `src_test` now seeks to the very end of a 9214-frame file (its ARM leg crashed before the fix) and of both
   fixtures, and runs under ASan+UBSan in the gate.
2. **A refused load changed the playing track's key and identity.** `app_load_track` set the key and the LINK peer before
   the load and cleared the track id after any failure — also when the file was refused before anything was unloaded (AAC
   since Addendum 36, the rate cap now): KEY SYNC jumped 5 semitones on air, the beacons carried track id 0 (a synced
   follower took MASTER) and CONTINUE lost its place. Refusals now return −2 and leave all three as they were.
3. **The slip shadow ignored the source/output ratio** (older: since Addendum 36 brought other rates): a 2 s slip loop came
   back 0.16 s short at 48 kHz, 1.08 s at 96. It now advances by the clock's rate and the ratio, as the clock does —
   44.1 kHz is unchanged. And with MASTER TEMPO on every slip came back late, +27 to +61 ms: the shadow runs in the clock's
   time, which is the stretcher's look-ahead ahead of what is heard. Two parts, the second from the second look below: the
   return lands that look-ahead back (`mdj_deck_stretch_lag`, shared with the heard position), and whatever resets the
   stretcher during a slip — the hot cue or the scratch grab that starts it, a MASTER TEMPO or KEY SHIFT toggle — takes the
   look-ahead it throws away out of the shadow too (`mdj_slip_unrender`). `deck_test` [20] runs every way into a slip (a
   loop, a hot cue held, a scratch grab, SLIP PAUSE, slip reverse) at 44.1, 48, 96 and 192 kHz, with and without MASTER
   TEMPO, against the same deck played straight through, and reads both back from the audio: 0.0 ms on the plain path,
   −1.5 to +1.4 ms with MASTER TEMPO but one loop at 192 kHz (+8.7 ms, inside the stretcher's ±12 ms search); limits 1 and
   12 ms. It fails 35 of the 40 cases on the code before the review (all but the plain 44.1 kHz ones) and 8 (hot cue and
   scratch with MASTER TEMPO) before the second look. This
   is the one change that alters a 44.1 kHz session: `sim_session.txt` (MASTER TEMPO on when its slip ends) renders
   differently and still self-checks.
4. **A damaged Xing count sized the first block for the worst case again** (as Addendum 53 always did): a count above four
   times the span's estimate is ignored now (`src_test`: 0x7fffffff → 4400 entries, not 52,158).
5. **Gate legs that could pass without doing their work:** the RAM and stack legs now require the loads, the LINK fetch and
   the key sync to have happened and the long file to cost at least the short one; [19] checks that the stretcher is really
   in (the 220 Hz tone at 220 Hz, at 164.8 Hz with the key shift); the 192 kHz master-tempo count is bounded both ways.
6. **Doc figures:** the Addendum 53 budget on the unit (the sim's LINK peak already held the server's stack), 2.3 % not
   ~4 %, the index's 0.55 MB per hour, the allocator — corrected above and in SAFETY D4.
7. **Known, left (Addendum 52): 96 kHz tracks lose treble at 0 % pitch.** The anti-aliasing bank is picked from the clock's
   whole rate, base ratio included, so 96 kHz (2.18×) gets the fs/6 bank: −2.1 dB at 12 kHz, −4.8 at 15, −7.5 at 17, −11.1 at
   19 (the reviewer's measurement); 44.1/48 kHz are flat, 176.4/192 kHz lose 1–4 dB. Picking the bank nearest fs/(2r) needs
   more banks than the five there are, so it is its own change, with `resample_test` cases to match.
8. **The add-on hash** was still the Addendum 53 one: pinned with the build (§10).
9. **Small:** a LINK load opened a remote lossless file three times (now one extra open, none for an `.mp3` path); a refused
   audio thread was reported as "no audio device" (now "no audio thread").

Verified by the reviewer: [19] fails on the Addendum 53 deck and passes on this one, six 44.1 kHz sessions byte-identical
between 53 and 54 before finding 3, the heard-position arithmetic in range on ARM (int64, no division), 256 KiB against
ARM `-fstack-usage` and the painted runs, the thread error paths (never joined, no cue written), every `mdj_src_open`
caller with the rate cap, `mremap` in the syscall audit, the kernel claims against the 2.6.31 and 4.2 sources, and nothing
on the boot, flash or persistent-state path.

**Second look**, on the fixes: the blocker confirmed gone on the device's own allocator (the ARM reproducer survives at
1022 … 32766 frames; the end-to-end sim with a late cue exits 0), the −2 path and `mdj_src_rate_of`'s file handling
checked on every path under ASan/LSan with a descriptor count, the slip cases asked about (reverse, SLIP PAUSE, a hot cue
released under the hand, the landing clamped at the track's start), the new gate counts and "it really loaded" checks
replicated, the stack figures re-measured. One should-fix — a MASTER TEMPO slip started by a hot cue or a scratch still
came back ~30 ms late, as the stretcher's reset at its start dropped look-ahead the shadow had counted — is fixed above
(item 3, `mdj_slip_unrender`), with [20] grown to cover it; one wrong cause in §3's stack note is corrected.

**Third look**, on that fix: right for every way into a slip, and harmless for seeks that start none (CUE, a needle search, a
beat jump: the next render puts the shadow back on the clock); [20]'s reference runs render exactly the slip runs' periods;
the image rebuilt by the reviewer from the reviewed sources has the pinned hash. Noted and left: MASTER TEMPO switched off
during a slip now lands at heard time, 24 ms behind a deck that plays through the same switch — that deck skips 24 ms
itself, because the stretcher's reset drops its look-ahead (kept: heard time is what stays in phase with another deck);
and two older slip cases for a later pass — touching the jog in CDJ mode resets the stretcher (+65 ms with MASTER TEMPO)
and its release ends a slip reverse early, and a seek and a slip-starting action in the same input poll start the shadow
from before the seek.

## 10. Image, verify run
The add-on image rebuilt from this tree is `mdj_addon.gci` sha256 `18ec82a8…0059` (11,672,096 bytes; the Addendum 50
boot path, every member identical to the Addendum 53 build but the player and `/etc/mdj_build.txt`, which names its hash);
`mdj_instrument_v2.gci` is unchanged (`ee97e38a…`). `logs/verify_addon.txt` is run #9: the release run (`MDJ_REAL`,
`MDJ_CLEAR=player`, no `MDJ_DEV`) with every leg required, 0 failures, 0 skips. Full hash:
`18ec82a86721c1a9772f14c152f24c082ee957163f340c3f1e85882b49780059`.

Run #8, on the same image, failed one of the boot emulator's 64 checks under the box's BusyBox: [9], a whole-disk FAT
stick carrying `MDJ_STOCK`. The checker found the hatch and went to the stock app — its log ends at "running STOCK
cdmp_next", its trace at the unmounts that come just before the stock app starts — but the stock stand-in's "stock start"
never came. That output fits two causes, as it records neither how long the scenario ran nor whether the checker was still
running: (a) the stand-in was started and killed before it wrote its line — in a test the checker exits, status 0, right
after it starts the stock app (`MDJ_TEST_ONESHOT`), and `run_ck` (`tests/boot_harness.sh`) killed the process group the
moment it saw that exit; (b) a process named `cdmp_next` elsewhere on the host kept the checker's stock loop waiting
(`pidof -s cdmp_next`, then `sleep 1`) until the 30 s limit. (a) is the likely one: `verify.sh` runs its legs one at a
time, nothing else ran while run #8 did (the one other session that evening had ended before it started), and before [9]
the only `cdmp_next` processes were the 2 s stand-ins of [4]–[8]. A stand-in that takes 0.3 s to write its line fails
(a)'s way 4 times in 4 under the old `run_ck`, with run #8's trace and log, and passes under the new one.

The fix is test code only; the checker, the boot path and the image are unchanged. When the checker exits with status 0
after handing the boot to stock (its log says "running STOCK cdmp_next" or "add-on: stock keeps the boot"), `run_ck` keeps
looking for the stop pattern until the scenario's limit, then gives the group the 0.5 s the running path gives it. Any
other end stops the wait at once, as before, so a line a child writes late cannot stand in for a checker that died; [19]
and [21], whose stop lines come from the watchdog and the player, now also require the checker to be running. [34] and
[35] had the same race with the LAN daemon's stand-in but stopped on the checker's own last log line, which is there before
it exits, so only the 0.5 s covered them; they now stop on the daemon's "netd start", which the wait covers however late
it comes (a daemon 1 s late failed [34] before and passes now). A failing scenario's dump now gives how long `run_ck`
waited, whether the checker was still running or its exit status, and at a time limit every process named `cdmp_next`: in
run #8's dump, (a) would have read ~2 s and an exit, (b) 30 s with the checker running and the other process listed (both
measured). An independent check of the fix, in two passes, found its first version too broad (it waited after any exit,
so [19] and [21] passed with a mutated checker that dies after starting the player), [34]/[35] covered for only 0.5 s, and
this account overstated; all of it is folded in above, and the second pass re-ran the suite and the experiments. The rc 43 scenario that failed once in Addendum 50, put down then to a slow `sync`, may have
been (a) too (its 60 s limit stays). Noted, left: three scenarios' stop patterns (`start .*start `) can never match, as
`grep` reads lines, so they run to their 30–40 s limits; their checks count the starts, so the results stand.

# Addendum 55 — Pro DJ Link: BEAT SYNC / MASTER with CDJs and DJM mixers; the library sized to the export

Addendum 54 ended on the room a CDJ-compatible Pro DJ Link layer would have, and on the library's tables as the first RAM
to save. Sander asked for both, starting with the RAM: "it needs to be compatible" with CDJs, and the project is to be
open-sourced later. This addendum moves BEAT SYNC and MASTER from Addendum 53's own LINK protocol onto **Pro DJ Link** —
the network protocol of Pioneer DJ / AlphaTheta players, mixers and rekordbox — so a CDJ, a DJM and an MDJ share one tempo
master; the player claims a player number, sends a CDJ's status and beat packets, and follows or leads by the protocol's
own handoff. Sharing the stick with CDJs (their dbserver and NFS protocols) is a later step: this addendum offers nothing
to browse. Only the player changed; v2 keeps its hash, the add-on image's moved (`docs/RELEASES.md`). Nothing here has run
against a real CDJ yet: the evidence is Deep Symmetry's hardware captures (CDJ-2000nexus and DJM-2000nexus only, §2), a CDJ
stand-in on a real (virtual) network, and the sim; BRINGUP §6b says what the unit and a CDJ still have to show. The
independent review (§9) found a crash, six protocol and timing defects and a gate leg that could not fail; all are fixed,
and the second of them — where the DAC is — changed how every beat is placed (§4). The first full gate run found the images
too big for the kernel's initramfs slot: libmad's 32 KB requantization table is now computed at start-up (§10). And the
ARMv5 builds' `__sync` helpers, which this addendum's atomics call, were never atomic: the player now links ones that are
(§11), which also covers a lock in the C library's malloc that has relied on them all along.

## 1. The library's tables sized to the export
`mdj_library.h` allocated every table at its cap (4096 tracks, 2048 names, 512 keys and so on): 2.54 MB per library
whatever the stick held, all of it locked RAM since Addendum 51, twice in a LINK session. The tables now grow by doubling
from 32 rows as the parse meets them (`mdj_lib_room`, the caps unchanged) and are trimmed to their rows when it ends
(`mdj_lib_trim`): on the real export far less than the caps. The parse is otherwise the same (a dump of every row
of the real export is identical before and after). A table with no rows is freed, and every reader is bounded by its
count — but two were not: BROWSE in the playlist view of an export with tracks and no playlists read the freed table through
NULL (§9, finding 1); both now go through `mdj_browse_open_selected`. `tests/lib_test.c` checks the trim, the bytes against
the caps, the names, an empty and a missing library, a cap that holds (3000 rows into 2048), and the real export with its
playlist tables hidden (`--no-playlists` also writes that copy for a sim session under ASan). With every page locked (32-bit
build, `--mlock`): the BEAT SYNC session peaks at **13.7 MB** (Addendum 54: 15.7), the LINK session at **14.6 MB** (18.6);
the gate's bounds drop from 17 and 21 MB to 15 and 16.

## 2. The protocol, and how it was checked
Source: Deep Symmetry's analysis of the protocol (James Elliott and contributors, the dysentery project: "DJ Link Packet
Analysis"), with their hardware captures as the reference (EPL-1.0). The captures are not part of this project:
`tests/real_dir.py --prolink DYSENTERY` copies the 18 of them into `MDJ_REAL/prolink/` (dysentery `f62a24ba`, 2026-08-02),
`tests/pcap_extract.py` turns them into one line per datagram (23,948 on ports 50000–50002), and the tests replay that. **All
of them come from CDJ-2000nexus players, DJM-2000nexus mixers and (5 datagrams) a Beat Link "Virtual CDJ"** — no NXS2, XDJ,
CDJ-3000 or rekordbox (the first draft of this addendum said otherwise: §9, finding 7). So what we read of a CDJ-3000 (its
0x200-byte status, its key and key shift), the NXS2 and XDJ status lengths, and the CDJ-3000-compatible bytes we announce
with rest on the analysis alone. Three ports, big-endian:
- **50000, presence.** The announcement (×3), then the three-stage claim of a player number (claim 1 ×3, claim 2 ×3 with the
  number, claim 3 ×3, 300 ms apart: the first claim 3 2.7 s after the first announcement), then a keep-alive every 2 s;
  a conflict answers a claim of a number in use; a settled player cuts a newcomer's claim short ("assignment finished");
  a DJM's channel port can assign a number. We announce in the CDJ-3000-compatible structure bytes that, per the analysis,
  older players accept. The number: `player_number=` (1–4) or the lowest free one (0, the default: a CDJ's AUTO); 1–4 all
  taken → no number, tried again every 10 s. A device's keep-alive for the number we are claiming, heard after our pick (a
  CDJ sends one every 2 s, and we pick 1.8 s in), counts as a conflict; a device that keeps our number alive after we hold it
  and ignores our conflict (the captures show no CDJ answering one) wins it at its next keep-alive — we are the guest — while
  between two of ours the higher IP yields at once (§9, finding 6).
- **50001, beats and the handoff.** A player broadcasts a beat packet at each beat it plays (the times to the next beat, the
  second, the next bar and so on, at +0 % pitch, the pitch, the track's BPM, the beat in the bar); the tempo-master handoff
  (a takeover request 0x26, its response 0x27), sync control 0x2a from a DJM (10 SYNC on, 20 off, 01 become master), the
  DJM's channels on air.
- **50002, status.** Every device unicasts its state to every other ~5 times a second and on each change. We send the
  CDJ-2000nexus 0x11c layout with the values that hardware sends: A (0x27) always 0 and P2 (0x8b) 0xfa moving, 0xfe stopped
  (the first draft sent the 0xd4 status's 0x7a/0x7e and an A of 1 while playing: §9); we read CDJ, NXS2, XDJ and CDJ-3000
  statuses and the DJM's. Our status names its track as one from our USB slot, so a CDJ, rekordbox or a Beat Link program may
  ask our dbserver for its metadata: nothing listens there, the connection is refused, nothing is served.

`mdj_prolink.h` is the codec and the claim; `tests/prolink_test.c` checks it field by field, decode(encode) for every kind,
every truncation of every packet and 20,000 random datagrams (ASan: nothing read past a datagram), the claim on a simulated
network (alone; the setting's number; conflicts both ways; a late keep-alive for our pick; a CDJ that ignores our conflict;
two of ours on one number; a settled player cutting a claim short; a mixer assigning; a full network; two of ours powered
up together) — and on the captures: of 23,948 datagrams, 23,930 of known kinds all decode (18 are kinds we do not read),
and our encoder **rebuilds every real packet byte for byte** except the announce structure byte 0x21 and the keep-alive's
0x35 (the CDJ-3000-compatible values we send on purpose) and, in statuses, the browse-context, media-slot and
display-settings blocks (`prolink_test.c` lists them): 4,115 keep-alives, 27 + 24 + 19 claims, 2 "assignment finished", 982
beats, 13 takeover and sync-control packets and 15,186 0x11c statuses; and the A and P2 we send are the ones those 15,186
carry (A 0 in all; P2 0xfa in all 800 with the play flag, 0xfe in 1825 of 1945 paused).

## 3. MASTER and SYNC the protocol's way (`mdj_sync.h`)
Addendum 53's election (a sequence number, then an id, over beacons) is gone; the protocol's handoff replaces it. A player
that wants master sends the master a takeover request; the master answers with a yield and names the newcomer in its
status's handoff field (Mh); the newcomer, seeing its number there, asserts master; the old master, seeing that, drops it,
sets Mh back to ff and its Sync_n one past any other player's. A master that stops while another deck is synced and
playing names that deck unasked; a master silent for **8 s** (four missed keep-alives: a player of ours loading a long
track from its main loop is silent for seconds — §9, finding 2) is replaced by a synced, playing deck. Our choices where the
protocol leaves them: SYNC with no master anywhere asks the player we hear (playing first) to become master with a sync
control 01; MASTER needs a player number; two masters with no handoff between them — the deck that is playing keeps it, both
playing or both not the lower number, and a deck that loses master that way while it plays as an established master (one
that took over from a silent master, or has been master 2 s) turns its SYNC off and stays at its tempo instead of jumping to
the other's (an election's tie inside 2 s still follows: the SYNC the DJ pressed); the peer table holds 12 and never drops
the master, the deck we follow or one a request is pending with (§9, finding 3).

Replaying the Sync-Master capture (two CDJ-2000nexus and a DJM-2000nexus passing master around) with us in player 2's
place, `sync_test` [15] does what the real CDJ did: each time the DJM told it to become master it asked player 3 (2 of 2),
each time player 3 or the DJM asked it yielded (2 of 2), and in all 224 statuses the real player 2 sent, our MASTER, Mh,
Sync_n and SYNC flag are the same. Our deck plays in the replay whenever the real player 2 did — it never did in that
capture, and no capture holds a stopped master's unsolicited handoff, so that rule rests on the analysis alone. That replay
changed two behaviours of Addendum 53, now as a CDJ has them:
- **SYNC is a button of its own.** A synced deck that takes master still shows SYNC, and follows the new master once it
  loses the role by a handoff; Addendum 53 freed every deck that lost master (to spare a deck on air a tempo step). A deck
  whose SYNC is off still stays free at its tempo. SYNC pressed while master changes only the button.
- **Taking master keeps the matched tempo,** not the pitch of the moment: during a catch the pitch runs up to 8 % off the
  master's tempo, and keeping that froze a deck 8 % slow (the sim's session found it: a mixer's "become master" 500 ms into a
  catch). The fader takeover still applies, so nothing jumps with the fader.
`sync_test` (rewritten) runs simulated players that exchange encoded statuses, beat packets and requests over a delayed
bus: [1]–[20] cover SYNC asking for a master, the catch, the takeover, MASTER by request, the unsolicited handoff, a silent
master, the range bound, presses at once, two and three decks asking each other, a request nobody answers, a DJM as master
and its sync controls, a master that stalls 3.5 s and one gone 9 s coming back stopped and playing, 15 devices against the
table, MASTER without a number.

## 4. Beats on time: where the DAC is, kernel receive times and a beat thread
**What is heard.** BEAT SYNC phases our deck on what is heard and our beat packet must leave when our beat is heard, as a
CDJ's does — and between the deck's playhead and the DAC sits the ALSA buffer. Addenda 53 and the first draft of this one
took that as a constant, (periods − ½) periods behind the render; but the audio thread renders a period and then blocks in
its write until a period of room frees, so a rendered period waits in its hands on top of a full buffer: between `periods`
and `periods + 1` periods, a period more than the constant on average (5.8 ms at 256 frames) with a period's sawtooth on top
(§9, finding 4). Between two MDJs that cancels; against a CDJ our beats would have left ~6 ms early and our audio landed ~6
ms late. Now the audio thread says where the DAC is (`mdj_outclock.h`): it records each period it writes — the heard position
before it, the rate the heard position moved at (measured: with MASTER TEMPO or KEY SHIFT the stretcher's clock reads the
source at another rate), its loop and the deck's generation; a loop entered from before its in-point is two pieces — and
after each write DELAY (after HWSYNC; while SYNC is lit or another Pro DJ Link device is heard — §9, second review) gives the
frames queued ahead of the DAC: walking that far back through the history gives the source frame at the DAC, published with
the time, the queue depth and the next two places where what is queued jumps (a hot cue, a load, a start or stop). The main
loop extrapolates to its own now and walks those stretches: the controller phases on the frame at the DAC, a beat is placed
when the DAC will reach it (through a queued jump, and after PLAY behind the paused periods still queued), and PLAY in phase
seeks ahead by what a change made now takes to be heard (with `audio_rewind`, by the margin the queue is given back to).
After an xrun or a reopen nothing is claimed until the DAC has surely started again; without a publication the corrected
average, (periods + ½) periods, stands in. What the DAC adds after the buffer is not in DELAY: BRINGUP §6b measures it
against a CDJ by recording both, and `sync_trim_us` (−20000..20000 µs, the 40th setting) takes it off.
`tests/outclock_test.c` holds it to the truth on a simulated output with ALSA's semantics: within 3 source frames of the
frame at the DAC at four geometries and two tempos, through loops, jumps with and without the rewind, late wake-ups, an xrun,
a load and PLAY after a pause; the old constant measures 250 frames (5.7 ms) early on average with a 265-frame sawtooth. The
sim publishes the same way behind a full buffer of the device's 4 × 256, so its sessions run this code.
**Inside loops** (§9, finding 5) the next beat heard is the loop's: a 2-beat loop over beats 6–7 sends 6 and 7 in turn (it
sent "8 (4/4)", the grid beat past the loop's end, at every wrap), a 1-beat loop its beat, and a loop shorter than a beat its
beat at the wraps a whole beat apart (every wrap of a half-beat loop would pull a follower half a beat to and fro);
`tests/loopbeat_check.py` checks the session `sim_loopbeats.txt` beat by beat against the loop's frames.
**What arrives.** A follower places the master's beat at its packet's arrival: the kernel's receive time (SO_TIMESTAMPNS,
turned from the realtime clock to the monotonic one with an offset read as real–monotonic–real, the pair whose real readings
are closest — a single reading could be shifted by a preemption between the two clocks, which a TSan run showed), not when
the main loop reads it, which can be a screen redraw later. On the box's 2.6.31 musl first asks for the time64 option (Linux
5.1), gets ENOPROTOOPT, retries the old one (Linux 2.6.22) and converts the old stamp in `recvmsg`; that path is checked on
the build machine's kernel with a 32-bit musl build asking for the old option directly (`MDJ_PLNET_TEST_OLD_TS`). qemu-user
implements neither option, so under qemu the read time is used and counted (`ts_missing`). For other MDJs the ping/pong delay
of the LINK beacons is taken off; on a cable it is microseconds.
**The beat thread.** The main loop posts our next beat up to 40 ms ahead; a thread sends it at that moment: `ppoll` on a pipe
with the time left, so a newer post (a seek, a tempo change) replaces it and wakes the thread at once, even when it is due
earlier; a cancel when the deck stops or a track is unloaded (a beat posted for the old track went out during the load
before: §9); a beat more than 20 ms late is dropped (a wrong beat is worse than none). The same beat number again goes out,
in a loop, at the wrap nearest a whole beat after the last and never within half a beat (outside a loop, 3/4 of a beat on),
and a posted beat due within 5 ms is not replaced by a later one (§9, second review). On a kernel without high-resolution
timers (`clock_getres` says so: one tick) the thread sleeps to a tick before the beat and reads the clock for the rest — up
to 10 ms a beat, ~1–2 % of the CPU at 128 BPM — at normal priority; the start log names the resolution. The mailbox between
the two threads is a seqlock of atomic words (acquire/release, no fences: correct on any core count, which the first draft,
leaning on compiler barriers and the box's one core, was not — §9; on the ARMv5 each such access is a call into a helper, and
those helpers had to become atomic themselves — §11); a ThreadSanitizer run of the network session found the beat thread
reading the broadcast address the main loop was rewriting each pass — now set only when it changes, through the same atomics.
The sockets bind without `SO_REUSEADDR`: on UDP it lets a second program share the port and take our unicast (`plnet_test`
found an instance it should have refused). On loopback (`plnet_test`): beats leave a median ~0.15 ms after their time (~0.03
ms on the coarse-timer path), a replacement due earlier is not held back, a 2000-post burst sends exactly the last.

## 5. The player (`mdj_player.c`)
The LINK port's address (Addendum 53's interface handling) starts the claim; `prolink=0` keeps the player off Pro DJ Link.
Every main-loop pass: one `poll` over the three sockets, at most 32 datagrams a port, each to the claim's device table, the
sync, or the on-air flag; the claim's packets; the sync's requests and answers; our status every 200 ms and on a change,
unicast to every device heard (the play state, the flags, the pitch, the BPM and beat at the DAC, Mm/Mh/Sync_n; the USB
fields say "no media", so no CDJ lists our stick to browse); our next beat to the thread. The other MDJ's beacon (version 2)
now carries what Pro DJ Link does not — its player number, whether it serves its stick, its track's key and key shift (KEY
SYNC; a CDJ-3000 sends its key in its status, older CDJs none) — once a second and on a change; a version-1 beacon is refused,
so both MDJs need this addendum. The LINK browse goes to MDJs only (from their beacons). The deck screen shows our player
number in a box beside the BPM, red while a DJM has our channel on air. MASTER is now a request when another player has it
("MASTER: ASKING PLAYER 2"), refused before a number is claimed ("MASTER: NO PLAYER NUMBER YET"); a lost number takes MASTER
with it; a deck that loses master to a returning one while it plays says "MASTER MOVED: SYNC OFF (PLAYING)".
`mdj_settings.h`: `prolink`, `player_number`, `sync_trim_us` (40 keys).
CPU, exact ARM instructions (`cpu_bench prolink`: the 500 Hz housekeeping and controller and the next-beat walk through the
output clock's stretches, the clock's 172 records and publications a second, three CDJs' statuses read, the master's beats,
our status and beats built): **2.38 M instructions a second**, 0.7 % of the ARM926's 360 MHz at one a cycle (Addendum 54: 1.2
M/s for Addendum 53's sync); two thirds of it is division, which this core does in software, and 0.14 M/s the atomic helpers
of §11. The sockets' kernel time, the DELAY ioctl after each write and, on a kernel without high-resolution timers, the beat
thread's last tick (above) come on top. RAM: the claim's table and output queue, the sockets and the output clock's history
are a few KB; the beat thread's painted stack reaches 560 bytes of its 256 KiB (`plnet_test`'s posts, cancels and burst,
painted).

## 6. Tests on a network, and the sim
- **`tests/prolink_interop.py`**: two network namespaces joined by a veth cable (`tests/netns_pair.py`, raw rtnetlink in
  Python's standard library), the player's sim with `--net` in one — Pro DJ Link exactly as on the box (the claim, kernel
  receive times, the beat thread, the output clock behind the sim's buffer), the sim paced to the wall clock — and
  `tools/mdj_prolink_peer.py` as player 2 in the other: a CDJ stand-in at 128 BPM, master, that times every beat packet it
  receives against its own beat clock. The player claims 1, SYNC locks (phase within 0.01 beat in the trace), and **player 2
  sees our beats about 0.2–1.2 ms after its own by their kernel receive times** (the median 0.5–0.8 ms over eleven runs) —
  most of that is the stand-in's own send latency, which the follower locks to; MASTER by request (its yield, our takeover,
  it drops); our beats stay within about 1 ms of its clock while we lead at the matched tempo; its request back is yielded
  and we follow again. The same with the ThreadSanitizer build (no race) and with the image's ARM binary under qemu (read
  times, so ~6 ms and 0.03 beat; its `-strace` file goes to the syscall audit). A failed setup takes its namespaces down, and
  the stand-in never outlives a run.
- **The sim** (`sim_sync.txt`, rewritten) has a player 2 of its own (`app_sim_peer_step`): its status every 200 ms, a beat at
  each of its beats, the handoff answers, driven by `PEER`, `PEERREQ`, `PEERCTL`, `PEERSYNC`, `PEERGONE`; `TRACE` is a trace
  point. `sync_check.py` checks Addendum 53's points (the catch, PLAY in phase also with a key shift, KEY SYNC, the takeover,
  the handover tempo, the hold band through the master's half-beat jump) on the protocol's handoff, plus SYNC asking for a
  master, a mixer's 10/01/20, a silent master still followed after 7 s and replaced after 8, our beat packets (spacing at our
  tempo, the bar count) and our status decoding to itself. `sim_loopbeats.txt` + `loopbeat_check.py`: the beats inside loops
  (§4); `sim_noplaylists.txt`: the browser on an export without playlists, under ASan.
- `tools/mdj_prolink_peer.py` is also the bring-up tool (BRINGUP §6a step 5, §6b); its codec is checked against
  `prolink_test`'s bytes. `tools/mdj_link_peer.py` speaks beacon version 2; its `master` command is gone.

## 7. The gate and the safety rules
New in `verify.sh`: §2 ARM builds of `prolink_test`, `plnet_test`, `lib_test`, `outclock_test`; §5 `prolink_test` (ASan), the
peer's codec, `plnet_test` (ASan, and TSan with no suppression), `lib_test` (ASan), `outclock_test` (ASan), the beat thread
among the `mdj_thread_start` users, `sync_test` and `link_test` and `mdj_link_peer.py` on the new semantics; §6 the 40
settings keys, the new BEAT SYNC session, the beats inside loops, the export without playlists (ASan), the captures
(`prolink_test` and the `sync_test` replay; with `MDJ_REAL/prolink`), the network session native and under TSan (root:
namespaces); §7 `prolink_test`, `lib_test`, `outclock_test` and `plnet_test` 32-bit (also with the old timestamp option), the
RAM bounds 15 and 16 MB; §8 the ARM tests, the captures under qemu (its PASSED line now, not words a FAIL line shares: §9,
finding 8), the ARM network session, the syscall audit with `plnet_test` and that session's strace (every call in 2.6.31 or a
musl time64 call with its fallback; musl's `setsockopt` 64 → 35 path seen), and the beat thread's painted stack. And for
§10–11: the player and every ARM build of its code link `atomics_mt.c` (the player with `--gc-sections`); `rq_table_test` on
the host, 32-bit with SSE and with the x87, and under qemu-arm; `atomics_test` under qemu-arm; §3 prints both images'
initramfs size against the cap. And for the second review (§9): §5 no allocator call in `audio_thread`; §6 every beat sent in
the BEAT SYNC and loop sessions, and none missing at player 2 on the network. SAFETY gains **D7** (Pro DJ Link: what we send,
what an arriving packet can change — the sync state and our number, nothing persistent — the beat thread's priority, no port
sharing, `prolink=0`), D4's lower figures and D5's rule that the audio thread never calls the allocator.

## 8. Files
`player/src/mdj_prolink.h`, `mdj_plnet.h`, `mdj_outclock.h`, `atomics_mt.c` (new); `src/mp3/layer3.c` (the requantization
table computed, §10); `mdj_sync.h` (rewritten on the protocol); `mdj_library.h` (the tables' growth and trim,
`mdj_browse_open_selected`); `mdj_link.h` (beacon version 2, the peer table's expiry, `no_ifconfig` reads only);
`mdj_settings.h`, `mdj_ui.h`, `mdj_player.c` (the integration, the output clock in the audio thread and the sim, the sim's
player 2, `--net`); `tests/prolink_test.c`, `plnet_test.c`, `lib_test.c`, `outclock_test.c`, `atomics_test.c`,
`rq_table_test.c`, `pcap_extract.py`, `netns_pair.py`, `prolink_interop.py`, `loopbeat_check.py`, `testdata/sim_prolink.txt`,
`testdata/sim_loopbeats.txt`, `testdata/sim_noplaylists.txt` (new); `tests/sync_test.c`, `sync_check.py`,
`testdata/sim_sync.txt` (rewritten); `tests/link_test.c`, `syscall_audit.py`, `real_dir.py`, `soak_run.py` (the player's ARM
link); `bench/cpu_bench.c` (`prolink`), `bench/armcount.sh`; `tools/mdj_prolink_peer.py` (new), `tools/mdj_link_peer.py`;
`verify.sh`; the READMEs, `docs/BRINGUP.md` (§5, §6a step 5, §6b), `docs/SAFETY.md` (D4, D5, D7), `docs/HARDWARE-ABI.md` (the
LINK port), `docs/RELEASES.md`.

## 9. The independent review, and what it changed
A reviewer who had not seen the work read the diff against Addendum 54 and ran its own programs against it (crafted exports,
a stalled master, a crowded network, loops on a real veth network with a passive listener, a late keep-alive, UBSan on
crafted packets). Nothing it found could brick the unit or write anything persistent. Its findings, and what each became:
1. **Blocker: a crash on an ordinary button press.** An export with tracks and no playlists: MENU opens the (empty) playlist
   view, BROWSE read `L->pl[sel]` — since §1 a freed table, before it a zeroed one — and the player segfaulted (the checker
   restarts it; five crashes in ten minutes and the unit falls back to stock). Both the device's BROWSE and the sim's OPEN now
   go through `mdj_browse_open_selected`, which checks the row against the count; `lib_test` hides the real export's playlist
   tables and opens, moves and draws the view; a sim session does the same under ASan (it fails on the old code with the
   reviewer's UBSan report).
2. **A master that stalls in a track load made an on-air deck jump** (−6.3 % in its run): the loading MDJ fell silent 3.5 s,
   the synced deck took master, the returning master kept it as the lower number and the synced deck followed its new track's
   tempo. Now a master is kept 8 s (four missed keep-alives), two masters resolve to the playing deck, and a deck that loses
   master that way while it plays as an established master turns SYNC off at its tempo (§3); `sync_test` [5], [17], [18].
3. **An 8-slot peer table dropped the master** with 9 devices or more, and its follower took master 1200 times in 20 s. The
   table holds 12 and never drops the master, the deck we follow or a pending request's peer; `sync_test` [19] (15 devices).
4. **The DAC was placed a period early,** and the tests could not see it (between MDJs it cancels; the sim had no buffer).
   The output clock (§4) measures it; `outclock_test` holds it to a simulated DAC, and the sim now runs behind a buffer. The
   remaining unknown — what the DAC adds after the buffer — is BRINGUP §6b's recording and `sync_trim_us`.
5. **Beat packets inside loops** carried the beat past the loop's end (or nothing, in a half-beat loop). Now the beat heard (§4);
   `loopbeat_check.py`.
6. **The claim could end with two devices on one number** (a CDJ's keep-alive heard after our pick, a CDJ that does not answer
   conflicts, a higher IP). Both cases now yield (§2); `prolink_test` [8] has the reviewer's case and the settled one.
7. **The captures cover fewer devices than claimed** (CDJ-2000nexus, DJM-2000nexus, a Beat Link virtual CDJ), and the
   "byte for byte" claim skipped two fixed bytes. Corrected here (§2), in the gate's leg and in SAFETY.
8. **The ARMv5 capture-replay leg could not fail:** it grepped words a FAIL line shares and ignored the exit code. It reads the
   PASSED line and the ok line now; the host leg the same.
Notes, also done: the 0x11c status's A and P2 as the hardware has them (checked against the 15,186 real ones); SAFETY D7 no
longer says nothing asks our stick (our status names a track in our USB slot: a dbserver lookup may come, and is refused);
the CDJ-3000 key-shift decode clamped before rounding (UBSan on a crafted packet); the beat's due time computed without the
64-bit overflow past 140,737 frames; MASTER before a number refused; a beat posted for a track no longer goes out during the
next load; the CPU figure counts the coarse-timer spin; the mailbox correct on any core count; the Sync-Master replay runs our
deck on player 2's real play state; the network harness cleans up after a failed setup and never leaves the stand-in running.
And one found by compiling the tests with the gate's flags: `sync_test`'s leg compiled with `-Werror` and GCC's
misleading-indentation warning, which the protocol header's one-line style trips; the leg now builds with the same
`-Wno-misleading-indentation` as the other A55 tests.
A second independent review read everything changed since the first — the fixes above, §10, §11 — and ran its own experiments
(a copy of the player recording as the device does, traced sessions, six network runs, the images rebuilt). Nothing it found
could brick the unit or write anything persistent; it rebuilt Addendum 54's add-on to its pinned hash and found this
addendum's different from it in the player and `/etc/mdj_build.txt` only. Its findings, and what each became:
1. **On the unit, the first beat of an auto loop was never sent.** When a loop pulls the playhead onto its in-point at the
   start of a render, `app_oc_period` corrects the period's start; the audio thread recorded the uncorrected one, the sim the
   corrected one — so the sim's `loopbeat_check` passed while the device's beat at the in-point never went out and the DAC
   was placed 7,119 frames off for a period (the reviewer's copy recording as the device did failed the check). The device
   and the sim now record through one function, `app_oc_record`, so the sim's sessions run what the device records.
2. **A beat about to go out could be cancelled or replaced.** A posted beat may be due up to a millisecond later than the
   latest estimate; a main-loop pass in that window found the next beat instead (in a loop, the next wrap) and cancelled or
   replaced the pending one: 4 of 73 beats in the BEAT SYNC session, one in a network run of six, all while following, during
   pitch corrections. A posted beat due within 5 ms now stays unless the deck jumped, loaded or stopped
   (`MDJ_PL_BEAT_HOLD_US`). The sim now logs each beat as it goes out; `sync_check.py` fails on a beat number skipped while
   playing (with the rule taken out: 3 beats lost, 31, 53 and 61), `loopbeat_check.py` checks the beats that went out rather
   than those posted, and `prolink_interop.py` fails on a gap of more than 1.5 beats at player 2 other than a beat the thread
   dropped as late (eleven runs of the fixed player: 57 beats received each time, no gap; of six runs of the reviewed one,
   one failed instead the re-lock check after the handoff back, −0.015 beat at 27 s and within 0.01 from 28 s, while this
   machine was busy compiling — nothing in the posting rule touches the controller).
3. – 5. **Numbers in this account**: the nearest tie is 2.94·10^-5 of a unit away ("within 3·10^-5" was wrong; 8.6·10^-5 for
   one that would change a stored entry), 46 small x take four to six Newton steps, the old due-time product overflowed past
   140,737,488 frames (53 minutes), not 140,737; and the player's size, the headroom and the table's cost were a build old
   (§10, §12). Corrected, in `layer3.c` and the player's comment too.
6. **The real-time audio thread called malloc and free** — its period buffer, at start and at exit, since before this
   addendum. zig's malloc spins on its lock; on one core a real-time thread spinning on a lock that a lower thread holds
   waits until the RT throttle lets that thread run (up to the throttle's period; without the throttle, for ever). The buffer
   is static now; SAFETY D5 says so, and a gate leg finds no allocator call in `audio_thread` (it fails on the reviewed
   code).
7. **DELAY after every period, whatever the settings** — two ioctls 172 times a second, a pattern the unit's 2.6.31 ALSA has
   not run. The audio thread now asks only while the clock is read — SYNC lit, or Pro DJ Link on with another device heard
   (the reviewer's suggestion on checking this fix: with `prolink` on by default, a unit alone on its network would have
   asked anyway) — and otherwise as in Addendum 54, after a key press for the latency probe; BRINGUP §6a step 6 says to
   compare against `prolink=0` with SYNC off if xruns appear that Addendum 54 did not have.
8. `atomics.c` was said to be for single-threaded programs; the probe has a second thread (which uses no such helper).
   The README, `verify.sh` and §11 now say "programs whose threads share nothing through these helpers". The probe's
   `ring_barrier` line never ran the kernel's barrier (`atomics.c`'s is empty, since before this addendum): BRINGUP's
   note on `probe.txt` says so. (Addendum 58 §18's third round: the second thread calls `__sync_synchronize`,
   `atomics.c`'s empty one, so this holds for the handshake only; musl's thread code in the same check calls the
   kernel's barrier on the unit's CPU.)
9. Lesser: the GPL notice also heads `layer3.c` now; a keep-alive from a 13th device (the table holds 12) was dropped before
   it was checked against our number — it is checked now (`prolink_test`, failing on the reviewed code); `atomics_test`'s
   acquire/release part shows on an x86 host that the helpers carry values, not that they order anything (its comment says
   so); the table is now writable memory, so a stray write would change decoding instead of faulting (accepted); no gate leg
   compares the add-on's members with the previous release's (the build script does: §12).
What it checked and found sound: `atomics_mt.c` from its disassembly (the helper's arguments, the retry, masked values,
zero-extended results; the player calls four of the helpers and no `__atomic_*` or 64-bit one), the call-site counts of §11,
the table bit for bit on all four arithmetics, the constructor in the garbage-collected binary's `.init_array`, the 49
symbols `--gc-sections` drops (all unreferenced) and a byte-identical rebuild from an empty cache, both seqlocks under C11
acquire/release, the output clock's rewinds, holds and 64-bit arithmetic, and that each test the first review's findings
added fails on the code that review read.
Checking these fixes turned up one more: `prolink_test`'s decode check compared beat structs with `memcmp`, padding included,
which a plain `-O2` build leaves unset — it failed there, and passed in the gate's sanitizer, 32-bit and ARM builds by
chance. It compares field by field now and passes at every optimisation level.
The same reviewer then checked the fixes: each right and complete, and each new test failing on the code it had read. It
found two more, both in the posting rule and only in loops shorter than half a beat. The rule that sends a loop's beat again
at the first wrap 3/4 of a beat after the last — the first review's fix for its finding 5, which both reviews had passed —
sent the beat of a quarter-beat loop 3/4 of a beat apart and of an eighth- to a thirty-second-beat loop 3/4 to 15/16 apart,
not a whole beat as §4 says; it is now the wrap nearest a whole beat (the first at or after a beat less half a loop). And the
window that tells the same beat re-timed from another occurrence (half a beat) took the next wrap of a loop under 40 ms for
the same beat, so it still replaced one about to go out; it is now half a beat or half the loop, the smaller.
`sim_loopbeats.txt` gains a quarter-, an eighth-, a sixteenth- and a thirty-second-beat loop (the last held 10 s): on the
reviewed code `loopbeat_check.py` fails (369–399 ms between beats; 27 of the thirty-second-beat loop's 29 beats went out),
now it passes (491–493 ms, every beat out). The reviewer also suggested asking DELAY only once another device is heard (done,
item 7), and noted two edges of the hold, both accepted: with the smallest buffer the driver takes (2 × 64 frames, 2.9 ms) a
held beat may not be rendered yet, and after an xrun a held beat whose audio was dropped still goes out (the outputs are
muted then).
Its check of those changes found one more, new with them: in a loop of 2 beats or more the threshold came to nothing, so a
pass just after a beat went out, the latest estimate still showing it a hair ahead, sent it again 0.17 ms later (twice in a
2-beat loop held 30 s); the threshold now never falls below half a beat, and outside loops it is the 3/4 beat it was. The
session's last loop is that 2-beat loop held 30 s, and `loopbeat_check.py` fails on a beat sent twice within half a beat (the
build without the floor: beats 37 and 36). Noted, accepted: a unit that hears no other device does not ask DELAY each period,
so beats it broadcasts to a listener that never announces itself (no keep-alive) are timed from the buffer's average, within
about ±3 ms.

## 10. Room in the image: libmad's table computed at start-up
The first full gate run of this addendum could not build either image. Gzipped, the initramfs came to 7,354,935 bytes for
the player test image and 7,357,625 for the add-on, over the 7,342,846 bytes the kernel has for it (Addendum 3: the gzip keeps
the stock one's length so nothing else in the kernel moves) by 12,089 and 14,779; both builders stopped there and wrote
nothing, as they are made to. Addendum 54's add-on had 8,635 bytes to spare, and this addendum's player is 42,512 bytes
bigger (463,172; 24,484 more after gzip): the protocol's codec and claim, the sync's handoff, the output clock, the beat
thread. Two changes make the room, neither in what the player does:
- **libmad's Layer III requantization table** — x^(4/3) for x up to 8206, 8207 entries of a 27-bit mantissa and an
  exponent, 32,828 bytes of nearly random constants (30,953 after gzip) — is computed when the program starts instead of
  compiled in. It is the only change to libmad, marked in `layer3.c` as its licence asks: a constructor computes x^(4/3) as
  (x·r)² with r = x^(-1/3) by Newton's method without a division (the unit's doubles are software, and division is their
  slowest operation), each x starting from the previous r, two or three steps; and rounds it as every entry of the shipped
  table is rounded (written m·2^e with m in [0.5, 1), m to 28 bits, halved). No exact x^(4/3) comes within 3·10^-5 of a unit
  of that rounding to a tie, and the computed value is within 4·10^-7 of a unit of the exact one, so any IEEE double
  arithmetic gives the same table: `tests/rq_table_test.c` includes `layer3.c` and compares all 8207 entries with
  `rq_table.dat` (kept for that) on the host, as 32-bit x86 with SSE and with the x87's extended precision, and under
  qemu-arm as the unit runs it, in software doubles — equal in all four, bit for bit — and checks `III_requantize` on it. It
  costs the unit about 21 M instructions once, when the player starts (about 0.1 s); the RAM is the same (the table moves from
  the program file's pages to its zeroed data). A first version with a division and normalising loops took 132 M.
- **The player is linked with `-ffunction-sections -fdata-sections -Wl,--gc-sections`**, which drops what nothing
  references: 13,496 bytes, dr_flac's unused 32-bit and float readers and libmad's timer formatting among them.
The player is 418,684 bytes, smaller than Addendum 54's, and the add-on's initramfs has 21,354 bytes to spare (§12; the
gate now prints both images' figures). The on-box tools keep their builds and their bytes. What would be next if a later
layer needs room: the resampler's anti-aliasing table (6.6 KB after gzip) computed the same way, then Thumb code for what
does not run per sample.

## 11. Atomic helpers for the player
ARMv5 has no atomic instruction, so the compiler turns an atomic access into a call of a `__sync_*` helper, and every ARM
build has linked `src/atomics.c`'s since Addendum 7 — "single-threaded helper, so non-atomic is correct": a load, a compare,
a store. Addendum 51's review found the player's own atomics lowered to them and took them out (single-writer words; "the
generated ARM code has no `__sync` call left"). This addendum brought them back: the acquire loads and release stores of the
beat mailbox and the output clock (§4) are `__sync_val_compare_and_swap_4(p, 0, 0)` and `__sync_lock_test_and_set_4` calls —
in the player as built, 47 acquire loads and 13 release stores in the main loop, 5 acquire loads in the beat thread and 96
release stores in the audio thread (the clock's record and publication). A compare-and-swap of 0 with 0 made of a load, a
compare and a store puts a stale 0 back over a word another thread wrote in between, and the audio thread, at a higher
priority, preempts the main loop anywhere. One more caller has been there all along: zig 0.17's C library, whose malloc
(`heap.SmpAllocator`) takes its lock with a 1-byte compare-and-swap and releases it with an exchange — with `atomics.c`, two
threads inside malloc at once can both hold it. On the unit's single core each needs a preemption inside a window of a few
instructions: rare, not impossible over hours. (The comments of the PCM ring, Addendum 41, and of the mailbox said such
accesses compile to plain loads and stores and the kernel's barrier; the compiler's output says otherwise, and both comments
now say what it does.)

`src/atomics_mt.c` (new) has the same helpers, atomic: loops on the kernel's `__kuser_cmpxchg` (0xffff0fc0; on an ARMv5
the kernel restarts it when it is interrupted, so nothing comes between its load and its store), the helper musl's own
locks call on this core — a musl program stops before `main` on a kernel without it, so nothing new is asked of the
unit's kernel. One- and two-byte operations work on the word that holds them; `__sync_synchronize` is
`__kuser_memory_barrier` when the helper page's version word says it is there (3 on 2.6.31), as musl does. The player
and every ARM build of its code that the tests run link it; `atomics.c` stays, unchanged, for the programs whose threads
share nothing through these helpers (`mdj_netd` forks, the input and output tests have one thread, `mdj_probe`'s second
thread uses none) — the cleared v2 image carries the probe byte for byte (Addendum 58 §18: the probe's second thread
calls `__sync_synchronize`, empty there and enough on one core, and since that addendum's first round the probe is no
longer v2's). `tests/atomics_test.c` checks them under qemu-arm, whose threads run in parallel on the host's cores: 4
threads × 200,000 rounds; fetch-and-add and compare-and-swap loops of 1, 2 and 4 bytes lose no increment (threads on
neighbouring bytes of one word), exchanges conserve their tokens, a byte spinlock keeps a plain counter exact,
acquire/release records are never read torn, malloc and free from all four keep every block intact. Linked with
`atomics.c` instead, the same threads lose thousands of updates (fetch-and-add 795,547 of 800,000; exchanges lose
tokens) and the spinlock deadlocks — a release overwritten by a racing test-and-set (measured here on two cores, not a
gate leg: how often it fails depends on the host).

The test also found a bug in the first version of `atomics_mt.c`, half of which `atomics.c` shares: the compiler passes a 1-
or 2-byte value in a register whose upper bits it leaves as they are — an expected 0xff as 0xffffffff, `o + 1` as 0x100 when
`o` is 0xff — while a `uint8_t` parameter is one the callee may assume cleared, so the masks were optimised away: a byte that
wrapped carried into its neighbour, and a compare-and-swap expecting 0xff (or -1 in a signed byte) stored nothing and
reported success — as `atomics.c`'s does. The helpers now take full registers, mask them and return zero-extended values,
which the callers assume (they compare with a zero-extending load); `atomics_test` checks those cases first, from one thread.
In `atomics.c`'s programs nothing passes such a value (malloc's lock byte is 0 or 1), so it stays as the v2 image has it.

## 12. The image and the gate
The add-on image rebuilt from this tree is `mdj_addon.gci` sha256 `5daa8c9b…8423` (11,672,096 bytes; the Addendum 50 boot
path, all 635 members identical to the Addendum 54 build but the player and `/etc/mdj_build.txt`, which names its hash); its
initramfs has 21,354 bytes to spare under the cap, the player test image's 24,966. `mdj_instrument_v2.gci` is unchanged
(`ee97e38a…`): its probe still links `atomics.c` and is rebuilt byte for byte. `logs/verify_addon.txt` is run #10: the release
run (`MDJ_REAL` with the captures, `MDJ_CLEAR=player`, as root, no `MDJ_DEV`) with every leg required, 0 failures, 0 skips.
Full hash: `5daa8c9b4135f21d0e5816b1f885fd624277a4496434b6db34689fb3b2708423`.
Three trial runs of the whole gate came before it, on the tree while it was still changing: the first found the images over
the cap (§10; the image legs after the build failed with it, and its logger leg could not run: this machine had lost its
qemu registration since Addendum 54's run); the second, the painted-stack build line (a `-c` compile given
`-Wl,--gc-sections`, which zig takes as a relocatable link that keeps nothing); the third failed only what a tree being edited
fails by design (the add-on's pinned hash, the tree unchanged by the run).

# Addendum 56 — handover; AlphaTheta's OneLibrary and the Pro DJ Link security notice (decisions, no image change)

Sander handed the project to a coding agent on 2026-10-19 and asked two questions first: would the player read
AlphaTheta's new library, and does it need a stick at all? This addendum records the answers and their sources, the
handover itself, what its two independent reviews changed, and a fault in the Addendum 55 player that the gate found on
the way (§5). Nothing that goes into an image changed: `mdj_instrument_v2.gci` (`ee97e38a…`) and `mdj_addon.gci`
(`5daa8c9b…`) rebuild byte for byte. No release run passed on the handover tree: runs #11 and #12 each failed only Pro DJ
Link network sessions, the fault of §5, and every other leg passed in both.

## 1. The handover
- **The documents.**
  - `HANDOVER.md` covers the status, the hard rules, the map, the setup and inputs, the release process with what
    each kind of change costs, the decisions, the open items, and a first session for the new agent.
  - `AGENTS.md` is the working rules for coding agents, and `CLAUDE.md` imports it.
  - `.gitignore` keeps these out of version control: Python caches; Gemini's firmware in any form (`.gci` images,
    and the `*.sb` copies and `mtd*.bin` dumps a v2 report carries); the unit's report and stick folders (`MDJ_DEBUG/`,
    `MDJ/`); captures; and sim output.
- **The release scripts.** `release/` holds the scripts behind the releases of Addenda 50–55, made general.
  - `build_images.sh` builds both images, with the player built twice to check it is deterministic. It exits 0 only
    when both match their pins.
  - `release_run.sh` makes the release run. First it checks the inputs against `release/inputs/` by name and
    content, with nothing extra allowed:
    - each of the four arguments against its own line of `private.sha256`;
    - every file of `MDJ_REAL` against `mdj_real.sha256` and `prolink.sha256` (52 files, the 18 captures included).
  - `finish_release.sh` checks the run, writes it into `logs/` under the name it is given, zips the tree and assembles
    the delivery. The name is a required argument: `verify_addon.txt` is for a run that clears a release, and a
    reproduction run that writes over it is a mistake the script no longer makes by default.
  - `manifest.sh` is verify.sh's tree hash.
  - `check_pins.py` checks that every document naming the images names the pinned ones.
  - `REVIEW_PROMPT.md` is the independent-review prompt as a template.
  - `inputs/pip_freeze.txt` is the whole Python environment of runs #10 to #12, for the dependencies `setup.sh` doesn't
    pin.
- **Changes outside `release/`.**
  - Two lines of `verify.sh` changed: its tree check and that leg's PASS text.
    - The check, and `release/manifest.sh`, now prune `./.git`, whether it is a directory or a worktree's file. An
      agent's `git status`, or an editor, rewrites `.git/index` during a run, and that failed the leg (first review,
      finding 6). `logs/` was already left out.
    - For a tree without `.git`, the hash is what it was: the Addendum 55 tree still hashes to run #10's logged
      `bbd0c6d9…`. With a `.git` directory or file added, and after `.git/index` is touched, it is the same again.
  - `setup.sh` now installs pip, git and unzip, and pins the Python modules to the versions of runs #10 to #12
    (pycryptodome 3.24.0, pillow 12.3.0, lief 1.0.0, pyrekordbox 0.4.4). All six pinned modules have wheels for
    Ubuntu 24.04's Python 3.12.
  - SAFETY's text for C1 said the brick audit plants 80 violations. The gate has counted 83 since Addendum 50; the
    text now says 83.
  - `docs/FINDINGS.md` and `docs/BRINGUP.md` were mode 600. They are now 644 like the rest: git keeps only the
    executable bit, so a clone's tree hash would have differed from the zip's.
- **Checks.**
  - `check_pins.py` passes on this tree, and fails on each planted error: a stale README pin, a RELEASES row that
    differs from `V3_SHA`, a status of NOT CLEARED, and a withdrawn hash in HANDOVER's status table.
  - `build_images.sh` rebuilt both pinned images, and listed the add-on's differences from the Addendum 54 build as
    exactly `usr/bin/mdj_player` and `etc/mdj_build.txt`.
  - A trial release run on a copy of the tree, with other builds running beside it, failed one leg: the ARMv5 Pro DJ
    Link network session under qemu, on timing. 20 of its 24 beat intervals as master were within 2 ms, and the leg
    needs 85 %; two late beats, each followed by an early one, were about 6 ms off. Run #11, with the machine to
    itself, passed it, as run #10 had. HANDOVER §10 says to run the gate on an idle machine.

## 2. OneLibrary, and why the player doesn't read it
- **What it is.** OneLibrary is rekordbox's Device Library Plus, renamed in October 2025 when djay Pro and Traktor
  took it up. It is `PIONEER/rekordbox/exportLibrary.db`, an SQLite database encrypted with SQLCipher 4:
  PBKDF2-HMAC-SHA512 with 256,000 iterations, AES-256-CBC, and an HMAC-SHA512 on each page. One key serves every
  stick, and the file sits beside the Device Library (`export.pdb`) that the player reads.
- **What rekordbox writes.** rekordbox 7.2.11 and later write both libraries when exporting to USB (AlphaTheta,
  2026-03-18). 7.2.12 was withdrawn over an export bug, so use 7.2.13 or later.
- **Which players read which.**
  - OneLibrary: the CDJ-3000X, CDJ-1500X, XDJ-AZ, XDJ-AN, OPUS-QUAD and OMNIS-DUO.
  - The Device Library: the CDJ-3000 (whose OneLibrary firmware 3.30 was withdrawn), the CDJ-2000NXS2 and older
    models.
  - No date has been announced for rekordbox to stop writing the Device Library.
- **When a stick fails on the MDJ.** Only when it carries OneLibrary alone: a stick made by djay Pro or Traktor, or
  by a future rekordbox.
- **The cost of reading it on the unit.**
  - Opening the database runs the key derivation: 256,000 iterations, or 512,000 SHA-512 compressions.
  - A plain C compression, built for the ARM926 the way the player is built (zig 0.17.0, `-Os`), executes **12,261
    ARM instructions per 128-byte block** under qemu-arm. `player/bench/armcount.sh` counted 24.5 M for 2,000 blocks,
    with a run of none subtracted. The review's independent count was 12,756.
  - 512,000 blocks are 6.3–6.5 G instructions: **at least 17–18 s** at 360 MHz and one instruction a cycle, before
    memory stalls. The derived key depends on each file's salt, so that is at least once per stick.
  - The benchmark isn't in the tree: it was a measurement for this decision, not a feature.
  - On top of that, the player would need a read-only SQLite reader, AES-256 and SHA-512, against 21,354 B of room in
    the image, and AlphaTheta's key would sit in a tree that is to be open-sourced.
- **Decision.** Sander's rule is "If it's not feasible we don't implement", so OneLibrary is not implemented. If
  rekordbox ever stops writing the Device Library, convert on the PC, not on the unit.

## 3. The Pro DJ Link security notice (August 2026), the media layer, and our own file service
- **The notice.** On 2026-08-08 AlphaTheta warned that a third party on a PRO DJ LINK network could view files on
  rekordbox computers and on the USB or SD media in connected CDJs and XDJs.
  - The researcher, as quoted by CDM, places the flaw in the NFS file service that Link Export and the players' media
    sharing use: it accepts any file path behind a hard-coded credential.
  - rekordbox 7.2.17 and 6.8.7 are partly fixed. AlphaTheta's status sheet lists the player firmware as "fix in
    progress" and the DJM mixers as not affected.
- **What it means here.**
  - The MDJ's sync (Addendum 55) uses no file service, and the mixers, which take part only in sync, are unaffected.
  - The media layer is deferred: browsing and loading from a CDJ's stick or from rekordbox (dbserver + NFS), and
    serving the MDJ's stick to CDJs. It waits until the fixes ship and it is known whether third-party players still
    get access.
  - BRINGUP §6b should be done on current CDJ firmware, since the fixes may change how the players behave.
- **Our own file service** (the review, finding 16).
  - The LINK file service (Addendum 53, SAFETY D6) confines every request to `Contents/` and `PIONEER/`, read-only,
    and never serves the stick's root. That avoids the any-path flaw.
  - It is not authenticated, though. It is on by default (`link_share=1`) and listens on every interface, so anyone
    on the same network can read the music and the export on the stick.
  - On a shared network, set `link_share=0`. Binding it to the LINK interface, a token, or opt-in sharing are an open
    item (HANDOVER.md §9).
  - A media layer, if it is built, must be at least as strict.
- **Does the MDJ need a stick?** Yes:
  - our player starts only when a stick with the `MDJ_PLAYER` marker is in at power-on, and without one the unit is
    stock (the brick-proof way back, so it stays);
  - the music can come from the other MDJ's stick over LINK, and a marker-only stick is enough for that, because with
    no library of its own MENU goes straight there;
  - AlphaTheta's cloud playback and the streaming services are tied to their own accounts, so they are out.

## 4. The independent reviews, and what they changed
A reviewer that hadn't seen the work read the handover, the scripts and this addendum against the tree. It ran §5's
input layout verbatim, the build script, the pin check with planted errors, and the finish script on a copy with a faked
run. It found no blocker. Its findings, and what each became:

| # | finding | what it became |
|---|---|---|
| 1 (high) | The boot-path lists left out `firmware/instrument/mdj_logger.sh`, v2's rc.local block | Added to HANDOVER §3 and AGENTS.md; the §7 table marks it "boot path: mandatory review" |
| 2 | Nothing governed development players (`MDJ/mdj_player`, `mdj_net.py deploy`) | A rule in HANDOVER §3 and AGENTS.md: only after BRINGUP §5 stage 3, from a tree with a clean `verify.sh` run (brick audit and syscall audit included), labelled not cleared, with the way to drop it |
| 3 | `check_pins.py` didn't read HANDOVER.md or AGENTS.md | It reads both; HANDOVER's table must name both pinned images; AGENTS.md names no hash any more |
| 4 | dysentery wasn't pinned, and verify.sh needs exactly 23,948 datagrams | Commit `f62a24ba947f9db4c1553bb2dc3ba76de1fecbb4` (still its HEAD); `release_run.sh` checks the captures by name, content and count |
| 5 | The sim example in HANDOVER §6 wrote into the tree | Every output now goes to `/tmp`; the example uses the synthetic fixtures |
| 6 | A `.git/` directory would fail the tree check | `verify.sh` and `manifest.sh` leave `.git/` out; the zip does too |
| 7 | The cost table rated the gate's own checkers as costing nothing | A row for them: independent review; selftests and counts kept |
| 8 | `check_pins.py` read "NOT CLEARED" as CLEARED | Statuses match exactly |
| 9 | `setup.sh` could fail on a fresh 24.04 (no pip), and its Python modules weren't pinned | Fixed, as §1 says |
| 10 | Script robustness: in-tree directories made before they were refused, a bad ROOT hashed the current directory, no outside-the-tree check for DELIVER_DIR, `build_images.sh` exiting 0 on a hash mismatch | All fixed; `build_images.sh` exits 3 on a mismatch |
| 11 | The inputs were never checked against `release/inputs/` | `release_run.sh` checks them before it starts |
| 12 | The RELEASES row is marked CLEARED before the run, and the review rules were worded differently in different places | HANDOVER §7 says the row counts only after the run and the finish pass, and what to do when a run fails. The review rule now reads the same everywhere: mandatory for the boot path (SAFETY G2); for the gate's checkers by the handover's own rule; and in practice for every release |
| 13 | What each image bakes was inaccurate for `atomics.c` (also in the add-on's three tools) and `firmware/instrument/` (only the logger is baked) | Corrected in HANDOVER and AGENTS.md |
| 14–18 | The zip name, two overstated claims ("measured", "answers most of the unknowns": three of seven), the LINK service's exposure (§3), `docs/images/` showing Sander's library, licences (libmad GPL-2.0-or-later; vendored licences in the file headers), and small wording | Corrected |
| 19 | The texts state run #11's result before it ran | §5 states what runs #11 and #12 really showed, and what the delivered tree is |

A second reviewer then checked those fixes, with the same rules and a stub in place of `verify.sh` for the release
script. It found no blocker and nothing that touches an image. Its findings, and what each became:

| # | finding | what it became |
|---|---|---|
| 1 | Run #11's result was stated before it existed, and the failed trial run wasn't recorded | §1 records the trial; §5 records runs #11 and #12 as they came out |
| 2 | Nothing warned that load or network namespaces beside a release run can fail it | HANDOVER §3 and §7, AGENTS.md and the review template say so: an idle machine, no interop tools beside a run, a timed leg rerun and never loosened |
| 3 | Version control could take in Gemini's firmware from a v2 report (`fw_copy*.sb`, `mtd0_boot.bin`) | `.gitignore` covers them, `MDJ_DEBUG/` and `MDJ/`; a rule keeps reports and diag folders out of the tree |
| 4 | The list of the gate's checkers left out tests SAFETY names as enforcement | The checkers are defined as `verify.sh`, every file a SAFETY "Checked by" line names, the image verifiers, the report checker and the release scripts |
| 5 | `release_run.sh` checked only part of `MDJ_REAL` | Every file of it is pinned (`mdj_real.sha256`) and checked by name and content |
| 6 | A `.git` that is a file was half excluded, and the zip took it in | `find` prunes `./.git` in either form; the zip leaves out a top-level `.git` file |
| 7 | `finish_release.sh`'s default log name could replace the clearing log | The name is now a required argument |
| 8 | A pin commit pushed early would publish an uncleared image as CLEARED | No push before `finish_release.sh` passes; revert the row if a release is abandoned |
| 9 | `check_pins.py` missed a withdrawn hash written in upper case, as a longer prefix, or without an ellipsis | It now looks for every withdrawn hash's first 8 hex digits in any form, and requires CLEARED beside a pinned hash in HANDOVER |
| 10 | The cost table said `verify.sh` affects no image, though its build lines define the bytes | A row of its own: those lines and their copy in `build_images.sh` stay identical, and a change moves both images |
| nits | The zip name; `build_images.sh` making OUT before its checks and calling Python without `-I`; binfmt "enabled" not checked; "one place" (it was two lines); the G2 attribution; 6 of SAFETY's 7 unknowns listed; git advice; file modes; unpinned dependencies; Python 3.12 | All fixed or recorded: `mdj_project.zip` throughout, checks first, `-I`, `enabled` checked, the wording, the seventh unknown, modes 644, `pip_freeze.txt`, and what was and wasn't tried under 3.12 (HANDOVER §5) |

## 5. Runs #11 and #12, and beats the player never sent
- **Run #11.** `logs/verify_run11.txt` ran on the tree as it stood after the reviews, with the machine to itself:
  200 PASS, 1 FAIL, 0 skip.
  - The failure was the native Pro DJ Link network session (verify.sh §6). Player 2 received 56 of our beats and saw
    one gap of 937 ms, two beats, at 19.7 s, while we were master.
  - The beat thread reported none dropped as late. The logs are in `logs/run11_interop/`.
- **Run #12.** `logs/verify_run12.txt` ran on the same tree with run #11's analysis written in, again with the machine to
  itself: 199 PASS, 2 FAIL, 0 skip. The logs are in `logs/run12_interop/`.
  - The native session saw our phase 0.015 beat off at 12 s, against the check's 0.01. Every beat was sent.
  - The ThreadSanitizer session found no race. Player 2 saw two gaps, at 5.7 s and 6.6 s: the thread dropped one beat
    as late, and beat 14 was never sent.
- **Everything else held.** Every other leg passed in both runs. Neither run changed the tree, and both images came out
  byte-identical to run #10's, the run that cleared them.
- **What happens**, from the player's own trace (`net.out`, `MDJ_SIM_TRACE`) in run #11:
  - Beat 41 went out on time.
  - Beat 42 was posted three times, each time due about 11.5 ms earlier than the last (…446 271, …434 676,
    …423 206 µs). The estimate of where the DAC is jumped forward by about two audio periods at a time, which is what a
    stall followed by a catch-up write looks like.
  - Before beat 42's time came, the estimate had passed beat 42 itself, so the next beat to post was 43. Beat 42 was
    still pending and more than 5 ms (`MDJ_PL_BEAT_HOLD_US`) from its time, so the posting rule (`pend && !same` →
    `bpost`) replaced it with 43.
  - Beat 42 never went out, and nothing counted it.
  - In run #12's ThreadSanitizer session, beat 14 was posted and re-timed 9.5 ms later as the tempo settled after SYNC.
    Beat 15 then replaced it the same way.
  - The second review of Addendum 55 (its finding 2) fixed this replacement within 5 ms of a beat's time. A larger
    forward jump of the clock estimate still loses the pending beat.
  - Run #12's native phase excursion is probably the same estimate's jitter, seen by the follower's phase control. That
    is not shown.
- **How often.** Forty network sessions have run since that fix:
  - on 2026-10-18, Addendum 55's eleven native sessions and the native, ThreadSanitizer and ARMv5 sessions of four gate
    runs (three trials and run #10);
  - on 2026-10-19, those three sessions in each of the handover's trial run, run #11 and run #12, and eight native
    sessions run on their own after run #12.
  - A beat was never sent in two of them: run #11's native session and run #12's ThreadSanitizer one.
  - A timing limit was missed in two: run #12's native phase, and the trial run's ARMv5 beat intervals while other
    builds ran beside it (§1).
  - The eight sessions run on their own all passed, 57 beats each with no gap.
- **What it costs.** No safety rule is touched: nothing is persistent, and the boot path is not involved. As master,
  and in the follower's catch after SYNC, the MDJ can skip one beat packet when its output-clock estimate jumps by
  more than 5 ms. A CDJ following it misses that one packet. The add-on image stays CLEARED, and `docs/RELEASES.md`
  notes the fault on its row.
- **The fix is the next agent's first task** (HANDOVER §9 item 1).
  - When the pending beat is the one just before the new one (same generation), and the clock says it has already been
    heard, send it now instead of replacing it. Giving the beat thread two slots would also work.
  - Count any beat that is superseded unsent, so the network check can tell it from a beat dropped as late.
  - A test must force the jump: the sim with an injected output stall of two or more periods just before a beat. Look
    at the phase control under the same stall.
  - It changes the player, so it is a release: a review, a new add-on hash, and the gate. Its release run is the first
    to pass on a tree after this addendum.
- **What the handover tree is.** It is run #12's tree (manifest `0991e3c9…`) plus the text that reports runs #11 and
  #12:
  - this addendum, `HANDOVER.md`, `README.md`, and the note on the add-on's row in `docs/RELEASES.md`;
  - comments in `setup.sh`, `release/finish_release.sh` and `release/inputs/pip_freeze.txt`.

  It also holds the logs in `logs/`, which the manifest leaves out. Apart from those comments, no code, test or check
  changed after run #12.

## 6. Sources
- AlphaTheta, Important notice for customers using USB devices (2026-03-18):
  https://alphatheta.com/en/information/important-notice-for-customers-using-usb-devices-with-our-dj-equipment/
- rekordbox, DJ brands unite to launch OneLibrary (2025-10): https://rekordbox.com/ja/2025/10/dj-brands-unite-to-launch-onelibrary/
- SaveMyGig, rekordbox USB: OneLibrary vs Device Library (reviewed 2026-08-31): https://www.savemygig.com/knowledge/pioneer-dj/rekordbox
- Digital DJ Tips, AlphaTheta pulls rekordbox 7.2.12: https://www.digitaldjtips.com/alphatheta-pulls-rekordbox-7-2-12-over-usb-export-bug/
- pyrekordbox, the Device Library Plus format: https://pyrekordbox.readthedocs.io/en/latest/formats/devicelib_plus.html
- baken PR #259 (SQLCipher 4 parameters of OneLibrary): https://github.com/M-Igashi/baken/pull/259
- Notes on `exportLibrary.db` (path): https://gist.github.com/0xdevalias/b803476793b56f7c45e6361799168eb0
- AlphaTheta, Important notice: security vulnerability in PRO DJ LINK (2026-08-08):
  https://alphatheta.com/en/information/important-notice-security-vulnerability-in-pro-dj-link/
- AlphaTheta, PRO DJ LINK vulnerability response status:
  https://downloads.support.alphatheta.com/documents/Support/NEWS_PRO_DJ_LINK_Vulnerability_Response_Status_en_001.pdf
- CDM, There's a major security hole in CDJs and rekordbox: https://cdm.link/theres-a-major-security-hole-in-cdjs-rekordbox-heres-whats-affected/

# Addendum 57 — the stock firmware and the rekordbox export taken apart again, independently; the handover reproduced (docs only, no image change)

After the handover (Addendum 56) Sander asked the new agent to reproduce the handover's first session and to reverse
engineer everything in `mdj_private_inputs.zip` — Gemini's stock 6.10 file and his rekordbox export — to see whether the
firmware is compatible with the MDJ-900s, with rekordbox exports as Pioneer players read them, and with CDJs/DJMs, without
any risk of a brick. This addendum records what was checked, how, and what it found. Nothing that goes into an image
changed: both images still rebuild to `ee97e38a…` and `5daa8c9b…`. The fixes are Addendum 58. The evidence (decompiled
Gemini code, the library) stays outside the tree, as the licence rules require.

## 1. The handover reproduced
- **The machine** is an unprivileged LXC container (Debian 12, no root). `setup.sh` ran unchanged in a privileged Docker
  `ubuntu:24.04` (24.04.5) container: gcc 13.3.0, qemu 8.2.2, ffmpeg 6.1.1, zig 0.17.0, zopfli 0.4.3 and the pinned modules,
  but Python 3.12.3 (runs #10 to #12 had 3.13.16). Every input matched `release/inputs/`; dysentery `f62a24ba…` is still HEAD.
- **`release/build_images.sh`** exited 0: both images byte-identical to their pins, 21,354 B of headroom.
- **Release run #13** (2026-10-19, 22.5 min): **184 PASS, 17 FAIL, 0 skip**; the tree was left as found, and the native
  and ARMv5 Pro DJ Link sessions passed (the ThreadSanitizer one could not start, below). All 17 failures come from the
  machine, each traced with a diagnostic copy of `verify.sh` that keeps the failing leg's output:
  - mknod is refused in the container's user namespace: the logger test's chroot, the boot emulator under BusyBox and dash,
    the boot soak, `stick_test` (host and ARMv5) and `ledproto_test` check [10] (host, 32-bit, ARMv5);
  - RLIMIT_MEMLOCK is capped at 8 MiB, so the two locked-RAM legs never load their track;
  - a write strips a setuid bit there, so imgverify's tree comparison sees `bin/busybox` 0755 instead of 04755 (every
    other imgverify check passed);
  - ThreadSanitizer often cannot start under that kernel's address-space randomisation; verify.sh's own three TSan legs pass
    verbatim under `setarch -R`, and the TSan network session passed in the diagnostic run;
  - dmesg is refused, so `mdj_net.py dmesg` exits 1.

  So no release can be cleared on that machine; the gate needs a VM (§7). The device-node legs did not pass there; they
  passed in runs #10 to #12. On the VM, `sysctl vm.mmap_rnd_bits` is checked and set to 28 if it reads 32: gcc 13's
  ThreadSanitizer fails with the same error on kernels that raise it (machine setup, not a test change).
- **Beyond the gate:** the image's own ARM binaries and verify.sh's ARMv5 tests, built with its exact lines, ran on a real
  ARMv5 kernel — Debian squeeze's signed `linux-image-2.6.32-5-versatile` (2.6.32-48squeeze6) under `qemu-system-arm -M
  versatilepb -cpu arm926 -m 256`, with the MDJ's own BusyBox 1.15 and glibc 2.5 as the init: **28 of 29 passed**, among
  them the probe, `atomics_test` (the kuser cmpxchg under real preemption), `stick_test` and `ledproto_test` as real root,
  the sim self-checks, and the locked-RAM sessions: 12.5 MB for 12 s of MP3, 13.6 MB for BEAT SYNC (≤ 15 MB), 14.4 MB for
  LINK (≤ 16 MB). The kernel's receive time came through musl's fallback to the old timestamp option. The one failure is
  `plnet_test`'s check that forces a 3 ms spin: on a kernel without high-resolution timers the sleep overshoots by up to a
  tick. The player itself spins a whole tick there (`mdj_plnet.h:96`), and its beats came out with a median error of
  61 µs. That kernel has
  VFP, so VFP is covered by the static audit only.

## 2. How
The project's own extractors (sbv2_unpack, sb_bootstream, extract_rootfs) and an independent decryptor; the kernel turned
back into an ELF from its kallsyms (23,472 symbols; vmlinux-to-elf); Ghidra 12.1.4 decompiling every function of
`cdmp_next` (4,328), the kernel (13,005), `modexample.ko`, `kobs-ng`, `cdmp_supervisor` and the LAN9500 modules; REA 6.7.0
evidence bundles for the driver, kobs-ng, cdmp_next and the kernel; the kernel's own compiled inflate and its
`/proc/asound/cards` code emulated with unicorn; flow-based ISA audits of our binaries; pyrekordbox 0.4.4 and Deep
Symmetry's crate-digger specification for the export; dysentery's protocol analysis for Pro DJ Link. Each area was checked
by a separate agent, its high-severity claims re-derived by a skeptic, then a red team and a completeness critic went over
the whole.

## 3. What the stock firmware confirms
- **The image** (SAFETY A1–A5): against stock, file bytes 0x000000–0x045960 (header, section table, both key slots, the
  boot tag and every bootlet) are identical; inside the decrypted section only the kernel LOAD's checksum, its CRC and the
  initramfs slot [0x16AC0, 0x7175BE) differ. All 91 command checksums, all 82 LOAD CRCs and both SHA-1s are right. The key
  dictionary and the DEK are stock's, so the images boot on whichever chip key stock boots on (slot 1 is the zero key;
  slot 0 an unknown one — "no fuses blown" was an inference).
- **The kernel unpacks our root filesystem exactly**: the stock kernel's compiled gunzip/zlib_inflate, emulated, turns the
  add-on's slot into 19,703,512 B identical to Python's zlib, and its unpack state machine builds the expected tree (stock's
  629 records, our 8 files, stock's trailer). The zero padding after the gzip is load-bearing (SAFETY A3). The vendor
  wrapper is asynchronous, and `kernel_init` waits for it before looking for `/init`.
- **No second root:** linux_prep always passes ATAG_INITRD2 0x40400000 + 4 MiB, inside the kernel image; the kernel rejects
  it ("overlaps in-use memory region") whatever the slot holds. The command line is `[-e ]console=ttySP1,115200
  lcd_panel=lms430 ssp1=mmc ssp2=gpmi user_debug=31`, chosen by an LRADC reading at power-on; no root=, init= or
  pivot_root. (The intro's "root=ubi0:rootfs" and Addendum 2's "boots from SD" were wrong; Addendum 44's "the unit type is
  not a GPIO strap" too: the LCD bootlet copies GPIO pins into PERSISTENT3[4:0] on every boot.)
- **The updater** treats our images as stock: SHIFT+USB runs `kobs-ng update -v -0 -d <file>` between FB00(1) and FB00(0),
  ignores its exit status and shows "Update OK" either way; kobs-ng verifies the whole file (header SHA-1, key slot, every
  checksum, the file SHA-1; not the LOAD CRCs) before it opens the flash, writes copy #0 and the LDLB, never copy #1, the
  NCB or the DBBT. "Current version" is compiled into cdmp_next. Flashing stock to undo stays available with the add-on.
- **Boot and hand-back:** the rc.local block is reached on every boot; cdmp_next's start-up (udevtrigger, the insmods,
  the mknods, fuse, nfs_init.sh) ignores every return code, so the checker's early insmods are harmless; cdmp_supervisor
  kills by name and never reboots; pull the stick and power-cycle gives a stock unit.
- **The kernel for our binaries:** syscall numbers 368 to 0xeffff go to `sys_ni_syscall` (-ENOSYS), so musl's time64 and
  statx fallbacks work; the kuser helpers are version 3; the one CPU entry is ARM926EJ-S with hwcaps 0x197 (no TLS, no VFP),
  so musl takes the kuser path; our binaries hold no instruction outside ARMv5TE except musl's runtime-selected v6/v7
  atomics; `sock_setsockopt` returns -ENOPROTOOPT for unknown options (musl's timestamp fallback); high-resolution timers
  are in; the RT throttle is 950 ms in 1 s; there is no watchdog driver, and nothing feeds one (the RTC watchdog is armed
  only by the restart path, which also sets PERSISTENT1 bit 31 — BRINGUP §4); the default cpufreq governor is userspace
  and nothing in stock touches it.
- **The driver** (SAFETY C5, C6, D1): the five ioctls the player sends cannot index out of range, dereference a user
  pointer or sleep in atomic context; every record carries mux 1, and GPIO 27 high is the stick on 0x05/0x0d; all five
  devices are single-open; the dangerous commands are reachable only by explicit ioctls. The long EJECT needs 4.0–4.1 s
  (the driver programs the 2 ms LRADC cadence itself), so the 3 s hatch keeps its margin.
- **Audio:** every ALSA ioctl the player uses is one the 2.6.31 kernel dispatches, with the same numbers and struct sizes;
  its sw and hw params are accepted; the DAC takes S16/S32 stereo at 8–192 kHz; card 1 is the DAC, as the stock app assumes,
  and `mdj_alsa_pick` picks it.
- **LINK:** stock's own protocol is UDP 6996 (discovery, numbers, tempo), NFS v3 for the files and netcat on TCP 50000 for
  directory dumps; nothing of it listens on our ports, so a stock unit A and our player cannot confuse or crash each other
  (nor browse or sync each other). The LAN9500 driver's EEPROM write paths are reachable only by ethtool or a private
  ioctl, which nothing on the box issues; the MAC it programs is random and lost at power-off.
- **Pro DJ Link:** our packets match dysentery's analysis field by field (claim, keep-alive, the 0x11c CDJ-2000nexus status,
  beats, handoff, sync control), and every datagram is parsed against its own length.

## 4. What it found — none of it a brick
- **The buttons are resistor-ladder codes, not bits** (HARDWARE-ABI). The player's word:bit keymap reads every mapped key
  as held at idle; with a track loaded, a real press fires PLAY/CUE/LOOP edges, and the default cue write-back then
  rewrites the track's ANLZ files on the stick (a harness fed the player realistic ladder records on host and ARMv5
  builds). SHIFT+EJECT and `MDJ_STOCK` still hand over. `MDJ_KEYMAP.txt` cannot express a ladder; only `MDJ_READONLY` stops
  every write. The tests built their records with zeroed keys — the Addendum 38 failure class on the input side.
- **The panel after a takeover:** the stock app draws by flipping the LCD between fb0 and the driver's own buffer, and
  nothing resets that when it is killed, so the panel can keep showing its last frame (about half of the takeovers that
  land after the stock app started drawing; with the dark-panel case below, at least half of all takeovers).
  When the takeover lands before cdmp_next's "init lcd", the console's 600 s blank timer stays armed, and on this kernel a
  blank oopses the panel driver (`release_panel` → `clk_put(NULL)`): the screen is dark until a power-cycle (SAFETY D1);
  the oops also kills the kernel's shared workqueue thread (inferred).
- **The takeover sends only SIGTERM**, and the stock handler calls `syslog()`, whose glibc 2.5 lock can deadlock in a
  handler: the stock app then holds the panel, the player exits 43, and the panel is dead until the stick is pulled and
  the unit power-cycled (rare).
- **The stock settings UBIFS often stays mounted under the player**, so the player's `sync()` makes it commit (SAFETY C1),
  once per settings or cue write: with the phantom presses, again and again.
- **Observe mode:** the read-only peek can race the stock app's mount and leave a FAT stick read-only for that session; the
  RAM copy of `MDJ/mdj_player` is never discarded in observe mode or after a hand-back (SAFETY B3).
- **Playlist entries:** `pdb_page_rows` (`mdj_library.h:103-104`) takes a page's row count from the byte at 0x18 or the
  u16 at 0x22; the number of row slots to walk is the low 13 bits of bytes 0x18–0x1a (num_row_offsets; the high 11 bits
  count the rows present). On Sander's export the player reads only part of the playlist entries — Addendum 21's
  playlist and entry counts were this misreading; the six playlist-entry pages with more than 255 rows lose 114, one
  playlist part of its entries.
  `tests/pdb_read.py` has the same heuristic and the LINK library copy uses the same reader; tracks are safe (≤ 24 rows a
  page). Tracks, artists, albums, keys, artwork, beat grids, cues and loops with colours, PWV5, PWV7/PWVC, the masked
  phrases, My Settings and non-ASCII text all read exactly as pyrekordbox reads them.
- **Cue write-back** writes the files in the form rekordbox 6 writes (pyrekordbox parses every one; no CDJ or rekordbox has
  read one yet) and keeps untouched tags byte-identical, but: a memory cue
  and a memory loop at the same position collapse into one and the other is deleted from the stick; a pending write after a
  stick swap lands on the other stick's file at the same path; `cue_write=0` is applied after the flag it should set
  (`mdj_player.c:1202-1203`), so it is ignored at power-on; more than 32 memory cues are cut to 32; rewritten comments lose
  rekordbox's trailing NUL; a cut write can leave `.tmp` files.
- **Audio:** the S/PDIF mirror is not non-blocking after all (the substream takes its flags at PREPARE, before the
  `fcntl`), and after a crash the stock app's full-scale settle can reach the outputs unmuted, because its mute wrapper
  thinks the outputs are muted already.
- **Pro DJ Link:** AUTO can take a number a CDJ set to a fixed number will want; only 1–4 are claimed; a nexus-format status
  carries no key, so a CDJ-3000's KEY SYNC cannot use the MDJ, while KEY SYNC on the MDJ shifts to the nearest key
  compatible with the master's (SAFETY D7); an XDJ-XZ's number assignment may loop; without `MDJ_NET` the player gives
  itself only a link-local address, so a rig whose router hands out addresses never hears it. The skipped-beat fix
  (HANDOVER §9 item 1) must not send a superseded beat late: as proposed it would go out 0–16 ms late, a phase kick to a
  follower of up to about 0.034 beat at 128 BPM (the beat the old code would have kept, ~21 ms late, 0.045), so send it
  only if the latest estimate says it was heard within ~2 ms, and otherwise drop it and count it.
- **Smaller:** the player's LED bits are placeholders (only 24 reach the LEDs; bit 21 is SLIP); the jog counts 1024 per
  sensor turn where the player assumes 2048; the stock app re-initialises the touch sensor hourly (EB00), the player
  never; `rmmod -f` of the driver panics and `rmmod -w` hangs (SAFETY E2); about one boot in 10,000 lockd or netd's
  beacon socket takes one of UDP 50000–50002 and Pro DJ Link is off for that session.

## 5. The paths to a brick, and the rules
Both need a person's action; neither is reachable by the code alone.
- **An update with a player stick in.** The takeover stops the stock app without checking for an update in progress. A
  SHIFT+USB update run while a `MDJ_PLAYER` stick is in the unit, if the stop lands between FB00(1) and FB00(0) (from before
  kobs-ng verifies the file to 1.5 s after it ends), leaves NAND_SECONDARY_BOOT set: the orphaned kobs-ng finishes, FB00(0)
  never runs, and the next reset boots copy #1, whose content only the v2 report shows. How long the window is was not
  settled — the review's estimates ran from a few seconds (the stock app's stick remount) to about 45 s after boot — but
  every estimate needs an update started while a `MDJ_PLAYER` stick is in the unit. BRINGUP §0 and SAFETY E3/F1 now forbid
  that; Addendum 58 adds the guard (no takeover while `kobs-ng` runs), which still leaves the 1.5 s after kobs-ng, so the
  rule stays.
- **The LAN shell on an untrusted network.** In observe mode with `MDJ_NET` (BRINGUP §5 stage 2) the stock app NFS-exports
  the stick root, token included, to every host, and that token opens the root shell that SAFETY E2 says can brick the unit
  by hand. BRINGUP §5 and SAFETY E1 now limit `MDJ_NET` to a network you trust. The stock app's own LINK receiver (UDP
  6996) also builds shell commands from unauthenticated peer data (inferred) — a risk of stock 6.10 itself, with or without
  the add-on; the same trusted-network rule covers it.

Nothing else found reaches a brick: no soft-brick path, no reboot loop (`kernel.panic_on_oops` is 0), and no persistent
write outside the stick except the PERSISTENT0 bit that stock sets too (SAFETY C2) and the stock UBIFS's own commits on
mtd1 (SAFETY C1).

## 6. The documents changed in this addendum
- RELEASES: the add-on row stays CLEARED for BRINGUP §5 stages 1 and 2; stage 3 (`MDJ_PLAYER`) is on hold until Addendum 58.
- BRINGUP: the opening box; §0, no update while a stick with `MDJ_PLAYER` or `MDJ_DEBUG` is in the unit; §4, PERSISTENT1
  bit 31; §5, the keymap and `mdj_input_test` lines, stage 1's read-only stick, `MDJ_NET` only on a trusted network, stage
  3 on hold; §6 and §6a step 2, the buttons are ladder codes and the report does not capture them; §6b, set
  `player_number=`, avoid a DHCP router, and a new step 9 (a CDJ reads a player-written stick); "if something goes wrong".
- SAFETY: A3 (why the padding), B3 (the peek's RAM copy), C1 (the current build's mtd1 commits), C2 (corrected: FE00 sets
  PERSISTENT0 bit 19, as stock does), C5 (DE00), D1 (never blank the display; its checks), D7 (the key shift; deck_test),
  E1 (the NFS export), E2 (`rmmod`), E3 (the update exception), F1 (the flashing stick alone), §4 step 4 (stage 3 on
  hold), §5 (whether a power-cycle clears NAND_SECONDARY_BOOT).
- HARDWARE-ABI: the ladder buttons, the touch field's 3-read delay, the jog sensor, 24 LED bits and the SLIP bit, `/dev/fbuf`'s flip,
  DE00 (the DAC sample-rate register, not its volume), FE00, the settle signal, the card names.
- HANDOVER, README, player/README and AGENTS: the status, the open items, and the rows that described the buttons, the
  touch field and the playlist count.
- The first review of this addendum (an agent that had not seen the work) found seventeen problems; all are fixed except
  three it raised against decisions Sander had already made (§7: DHCP later, the added fixes, the VM), which it did not
  know of. A second reviewer checked those fixes: one was incomplete (the reflash advice in two more places), one number
  was wrong (the beat kick: 0.034, not 0.045 beat), and nine statements contradicted the new rules or were stale; all
  eleven are fixed as it worded them. The final text was not reviewed a third time.

## 7. Decisions (Sander, 2026-10-23)
A second agent Sander consulted proposed the order of the work; the agent assessed that plan, and Sander answered its
questions. The plan named the fix release Addendum 57; one addendum per change set (AGENTS) makes this docs set 57 and
the fix release 58.
- **Bring-up:** BRINGUP §1–§4 go ahead now with the cleared v2 (`ee97e38a…`); §5 stops after stage 2.
- **The gate machine:** an Ubuntu 24.04 VM (Sander's choice over a privileged container). Before any
  code changes, the gate is reproduced there; the only failure allowed is the known skipped beat.
- **Addendum 58, the fix release** (HANDOVER §7 in full: failing-first tests, an independent review — mandatory, since the
  boot path changes — and a release run with 0 FAIL and 0 skip under `MDJ_CLEAR=player`): the update guard and SIGKILL after
  about 8 s of SIGTERM in the checker (the checker is baked into both images, so v2 moves too and is cleared again); in the
  player the ladder button decode, the fb0 pan and the stock console escapes, `fsync` instead of `sync()`, the packed row
  count (also in `tests/pdb_read.py`, with verify.sh comparing playlist-entry totals), the skipped beat (sent only if heard
  within ~2 ms, §4), and the write-back edge cases (`cue_write=0` first) — the plan's list; and, proposed in the assessment
  and approved by Sander, the mute on a crash, the non-blocking mirror, and the LED map and jog default. The button, LED
  and jog values stay marked unverified until the unit gives them (BRINGUP §6a).
- **DHCP before link-local:** the plan had it in the fix release; Sander moved it to a later release of its own (it changes
  SAFETY D6 and needs a test network with a DHCP server).

## 8. What only the unit can answer (the power-cycle question added to SAFETY §5, the ladder values to BRINGUP §6a, the CDJ read-back to BRINGUP §6b step 9)
Each key's ladder value, the LED wiring and the jog counts per platter turn; whether a power-cycle clears a set
NAND_SECONDARY_BOOT bit; how often a takeover lands before "init lcd"; whether a CDJ reads a stick the player has written;
and the CDJ checks of BRINGUP §6b.


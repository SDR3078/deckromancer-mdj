# Gemini MDJ-900 / MDJ-1000 firmware — reverse-engineering findings

> **Addenda 1–57, closed, are in `docs/FINDINGS-archive.md`**, moved there unchanged on
> 2026-11-15 (Sander's decision, `docs/DECISIONS.md` Q66), **and Addenda 58–89 in
> `docs/FINDINGS-archive-2.md`**, moved there unchanged on 2026-12-17 (Q265): a reference to
> "FINDINGS Addendum N", here or anywhere in the project, means the first archive for N up to 57 and the second for N from 58 to 89. `docs/DECISIONS.md` has every question put to Sander
> since 2026-10-19 with his answer, in the question's words and his, and, chosen by Claude, his decisions in the chat.
> (Since release A65 the addenda are a file each in this folder, and `docs/FINDINGS.md`, whose head this was, is
> [their index](../FINDINGS.md). `docs/DECISIONS.md` is in the maintainer's tree alone.)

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


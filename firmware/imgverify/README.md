# imgverify — independent pre-boot verification of MDJ-900/500 `.gci` images

Verifies a custom Gemini MDJ firmware image at the **two layers that run before any
userspace**, with code that is independent of this project's own packer
(`sbv2_pack.py` / `initramfs_rebuild.py` / `build_*_fw.py`):

- **L0 — i.MX23 mask-ROM acceptance** of the SB v2 boot stream. The primary
  verdict is **Rockbox `sbtoelf`**, built from vendored source and run with the
  all-zero key (`-z`). An independent C decryptor (`sbsecdump`, on vendored
  tomcrypt) re-checks the header SHA-1, the zero-key DEK unwrap and the final
  file-SHA-1 trailer even when `sbtoelf` aborts early, and `diff_sections.py`
  walks every instruction (seed-0x5a checksum + SB CRC-32) and diffs each image
  against stock at the byte/instruction level.
- **L1 — Linux 2.6.31 initramfs unpack.** The **real** kernel `unpack_to_rootfs()`
  and its gunzip (vendored `init/initramfs.c`, `lib/decompress_inflate.c`,
  `lib/zlib_inflate/*`) are compiled against thin shim headers and run over the
  image's embedded `__initramfs`, writing into a sandbox through `sys_*` shims.
  `compare_tree.py` checks the resulting tree (path/mode/size/sha256/symlink,
  last-writer-wins) against an independent cpio read.

## Run

```sh
./imgverify.sh STOCK.gci IMAGE.gci [IMAGE.gci ...]
```

`STOCK.gci` is the known-good calibration image (must pass every check) and the
byte-diff baseline; the rest are the images under test. Everything is compiled
from the vendored sources in this directory at run time — **no network is
required**. Needs only `gcc` and `python3` (stdlib `zlib`/`hashlib`). Build
output goes to a fresh temp dir; the script prints `PASS`/`FAIL` per check and
exits non-zero if any check fails. Only `build.sh` can be run alone to just
compile the tools.

A known-answer self-test (`make_selftest_cpio.py`) exercises the kernel paths the
three images don't contain (a hardlink pair with colliding dev/ino → `maybe_link`,
a replaced path, a symlink).

## Third-party sources (provenance)

| Path | Upstream | Commit / tag | License |
|---|---|---|---|
| `vendor/rockbox/utils/imxtools/sbtools/` | github.com/Rockbox/rockbox | `d56211c7fc476242fc37e37853deeeecd174c1fd` (master, 2026-10-10) | GPL-2.0-or-later |
| `vendor/rockbox/utils/tomcrypt/` (AES, CBC, SHA-1 subset) | github.com/Rockbox/rockbox (bundled LibTomCrypt) | same commit | Public domain / WTFPL (dual) |
| `vendor/rockbox-cb8a98e3/utils/imxtools/sbtools/` | github.com/Rockbox/rockbox | `cb8a98e365c0b69e068dc077eb5d68dd4a29a1ad` (2014-08-31; last pre-tomcrypt revision with self-contained C `aes128.c`/`sha1.c`) | GPL-2.0-or-later |
| `vendor/linux-2.6.31/{init/initramfs.c, lib/decompress_inflate.c, lib/zlib_inflate/*, include/linux/{zlib,zconf,zutil}.h, include/linux/decompress/{generic,mm}.h}` | github.com/torvalds/linux | tag `v2.6.31` (commit `74fca6a42863ffacaf7ba6f1936a9f228950f657`) | GPL-2.0 (zlib_inflate: zlib license) |

Vendored files are unmodified and keep their original license headers.

Two Rockbox checkouts are vendored on purpose: the current master `sbtoelf` builds
with no external library (its crypto is the in-tree tomcrypt), but its raw/ROM-order
mode has a regression; the 2014 `cb8a98e3` revision has self-contained C crypto and a
working ROM-order (`-r`) walk. `imgverify.sh` runs master in section mode and the
legacy build in raw mode, and both must accept the stream.

## Our support code (not third-party)

- `harness/sbsecdump.c` — SB v2 zero-key decryptor (links vendored tomcrypt); emits
  the decrypted boot section plus header/file SHA-1 verdicts.
- `harness/diff_sections.py` — instruction walk (seed-0x5a checksum, SB CRC-32) and
  byte-level diff vs stock; classifies diffs as initramfs / LOAD-crc / LOAD-chk /
  other. zlib stdlib only.
- `harness/carve_initramfs.py` — carves the exact `__initramfs` blob and reports the
  gzip flags / trailing-pad facts the 2.6.31 gunzip depends on.
- `harness/{initramfs_unit.c, harness_main.c, sbx.c, sbx.h, harness_api.h, kinc/}` —
  the L1 harness: `initramfs_unit.c` `#include`s the vendored `init/initramfs.c`
  against the shim `kinc/linux/*` headers; `sbx.c` is the libc sandbox backend;
  `harness_main.c` is the driver. `kinc/` holds minimal shim kernel headers.
- `compat/libusb-stub/libusb.h` — build-only stand-in so the legacy Rockbox crypto.c
  (which also has an unused "read key over USB" path) links without libusb; imgverify
  never uses that path (always `-z`).
- `harness/compare_tree.py`, `harness/make_selftest_cpio.py` — L1 tree check and KAT.

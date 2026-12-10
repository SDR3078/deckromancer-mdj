# re/ — the reverse-engineering helpers of the early addenda

Not needed to build or verify anything. They are kept for the day a newer Gemini firmware has to be taken apart the
same way (FINDINGS Addenda 1–3, in `docs/FINDINGS-archive.md`).
They run on a copy of a firmware file on the PC, read only, and never touch the unit.

| file | what |
|---|---|
| `sbv2_unpack.py` | SB v2 decryptor/unpacker: zero key, CBC-MAC and SHA-1 checked, writes the decrypted sections (`firmware/sbv2_pack.py` is the maintained implementation of the same format) |
| `sb_bootstream.py` | walks a decrypted boot section's command stream, dumps the LOAD payloads and rebuilds the RAM image |
| `triage.sh` | first-pass analysis of a firmware blob into `./out/`: header/footer hex, entropy, binwalk signature and opcode scans, an unblob carve, and a strings report tuned for SoC/OS/panel/USB clues |
| `setup-re.sh` | the RE toolchain of those addenda: radare2, binwalk, unblob, Ghidra, multiarch binutils |
| `notes/` | not in the public copy (made from Gemini's firmware). What that pass produced: `ls -l` listings of the stock rootfs's binary folders (`dj-binaries.txt`), every LOAD of the boot stream with address, length and CRC (`loadmap.txt`), the stock rootfs with file sizes (`rootfs-manifest.txt`) |

Gemini's own `cdmp_next` binary used to sit in the project tree as `artifacts/cdmp_next`. It isn't here anymore. Take
it from the stock image when it's needed: `firmware/extract_rootfs.sh cdmpnext_update_6.10.gci DIR`, then
`DIR/usr/bin/cdmp_next`.

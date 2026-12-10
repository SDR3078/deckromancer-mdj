#!/usr/bin/env bash
# triage.sh — first-pass analysis of the Gemini MDJ-900/1000 firmware blob.
# Usage: ./triage.sh cdmpnext_update_6.10.gci
# Produces ./out/ with: header dump, entropy plot, binwalk signature + opcode scans,
# unblob carve, and a strings report tuned for SoC / OS / panel / USB-descriptor clues.
set -uo pipefail
FW="${1:?usage: triage.sh <firmware.gci>}"
OUT="./out"; mkdir -p "$OUT"
SZ=$(stat -c%s "$FW")
echo "=== $FW : $SZ bytes ($(numfmt --to=iec $SZ)) ===" | tee "$OUT/00-summary.txt"

echo "[*] header / footer hex"
xxd -l 512 "$FW" > "$OUT/01-header.hex"
tail -c 512 "$FW" | xxd > "$OUT/02-footer.hex"
# first 16 bytes as a quick magic fingerprint
echo "magic16: $(xxd -p -l16 "$FW")" | tee -a "$OUT/00-summary.txt"

echo "[*] file(1) guess"
file "$FW" | tee -a "$OUT/00-summary.txt"

echo "[*] entropy (binwalk -E) -> whole-image compression/encryption map"
binwalk -E -J "$FW" > "$OUT/03-entropy.txt" 2>&1 || true
mv *.png "$OUT/" 2>/dev/null || true

echo "[*] signature scan (binwalk)"
binwalk "$FW" | tee "$OUT/04-signatures.txt"

echo "[*] opcode/architecture scan (binwalk -A) — top hits per arch"
binwalk -A "$FW" > "$OUT/05-opcodes-full.txt" 2>&1 || true
grep -oE '(ARM|MIPS|MIPSEL|PPC|x86|AArch64|ARMEB|Blackfin|SuperH|SH|ARM64|Thumb)[^,]*(instructions|prologue|epilogue)' \
  "$OUT/05-opcodes-full.txt" | sort | uniq -c | sort -rn | tee "$OUT/05-opcodes-histogram.txt"

echo "[*] unblob recursive carve -> $OUT/unblob/"
unblob -e "$OUT/unblob" "$FW" > "$OUT/06-unblob.log" 2>&1 || true
echo "    extracted files:"; find "$OUT/unblob" -type f 2>/dev/null | wc -l

echo "[*] targeted strings (ascii>=6 and utf-16le)"
strings -n 6 -t x "$FW" > "$OUT/07-strings-ascii.txt"
strings -n 6 -e l "$FW" > "$OUT/07-strings-utf16.txt"
# grep buckets that actually tell us something
pat_os='Linux|vmlinux|U-Boot|uboot|eCos|ThreadX|FreeRTOS|Nucleus|VxWorks|uC/OS|RTEMS|Keil|busybox|BusyBox|GCC:|gcc version|(GNU)'
pat_soc='Rockchip|RK3[0-9]{3}|Allwinner|sun[0-9]i|Amlogic|Ingenic|JZ4[0-9]{3}|Freescale|i\.MX|Samsung|S5P|Exynos|STM32|Blackfin|ADSP|TI |OMAP|Sitara|AM335|DaVinci|Novatek|NT9|Telechips|TCC|MStar|SigmaStar|Cirrus|CS[0-9]{4}'
pat_fs='squashfs|cramfs|jffs2|yaffs|ubifs|ext[234]|fatfs|FatFs|exfat|NTFS|ntfs-3g|HFS|hfsplus'
pat_disp='ILI9|ST7|HX8|OTM|NT35|LVDS|MIPI|DSI|framebuffer|/dev/fb|DirectFB|480|272|800x480|480x272|resolution'
pat_usb='bInterfaceClass|iManufacturer|iProduct|MIDIStreaming|AudioControl|HID|usb_|dwc|musb| encdescriptor|AudioStreaming'
pat_dj='rekordbox|Serato|Traktor|VirtualDJ|VCase|vCase|BPM|beatgrid|timecode|SPDIF|S/PDIF|LINK|hotcue|HotCue|pitch|keylock'
for name in os soc fs disp usb dj; do
  var="pat_$name"; pat="${!var}"
  { echo "### $name"; grep -aEi "$pat" "$OUT/07-strings-ascii.txt" | head -60
    echo "--- utf16 ---"; grep -aEi "$pat" "$OUT/07-strings-utf16.txt" | head -30; } \
    > "$OUT/08-clues-$name.txt"
  echo "    $name hits: $(grep -c . "$OUT/08-clues-$name.txt")"
done

echo
echo "=== DONE. Read $OUT/00-summary.txt, 05-opcodes-histogram.txt, then 08-clues-*.txt ==="

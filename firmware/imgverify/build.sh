#!/usr/bin/env bash
# build.sh — compile every imgverify tool from the vendored sources in this tree.
# No network. Produces binaries under $IMGV_BUILD (default: a tmp dir printed on
# stdout as "BUILD_DIR=..."). Sourced by imgverify.sh; runnable standalone to just
# build. Exit nonzero if any tool fails to build.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RB="$HERE/vendor/rockbox/utils"
RBL="$HERE/vendor/rockbox-cb8a98e3/utils/imxtools/sbtools"
LX="$HERE/vendor/linux-2.6.31"
K="$HERE/harness/kinc"
H="$HERE/harness"
STUB="$HERE/compat/libusb-stub"
: "${CC:=gcc}"
: "${IMGV_BUILD:=$(mktemp -d)}"
B="$IMGV_BUILD"
mkdir -p "$B"
rc=0
log(){ printf '%s\n' "$*"; }

# ---- tomcrypt (AES + CBC + SHA-1), vendored subset ----
TC="$RB/tomcrypt"
mkdir -p "$B/tc"
tc_srcs="src/ciphers/aes/aes.c src/ciphers/aes/aes_tab.c \
 src/misc/crypt/crypt_argchk.c src/misc/crypt/crypt_register_cipher.c \
 src/misc/crypt/crypt_cipher_is_valid.c src/misc/crypt/crypt_cipher_descriptor.c \
 src/misc/zeromem.c src/misc/compare_testvector.c \
 src/modes/cbc/cbc_start.c src/modes/cbc/cbc_decrypt.c src/modes/cbc/cbc_encrypt.c \
 src/hashes/sha1.c"
ok=1
for s in $tc_srcs; do
  $CC -O2 -std=c99 -I"$TC/src/headers" -c -o "$B/tc/$(echo "$s"|tr / _).o" "$TC/$s" 2>>"$B/build.log" || ok=0
done
ar rcs "$B/librbtomcrypt.a" "$B"/tc/*.o 2>>"$B/build.log" || ok=0
[ $ok = 1 ] && log "PASS  build tomcrypt (AES/CBC/SHA-1)" || { log "FAIL  build tomcrypt"; rc=1; }

# ---- sbtoelf (current master; tomcrypt crypto, no external libs) ----
ok=1; mkdir -p "$B/m"
for s in sbtoelf crc crypto xorcrypt dbparser elf misc sb sb1; do
  $CC -O2 -std=c99 -I"$TC/src/headers" -c -o "$B/m/$s.o" "$RB/imxtools/sbtools/$s.c" 2>>"$B/build.log" || ok=0
done
$CC -o "$B/sbtoelf" "$B"/m/*.o "$B/librbtomcrypt.a" 2>>"$B/build.log" || ok=0
[ $ok = 1 ] && log "PASS  build sbtoelf (rockbox master, tomcrypt)" || { log "FAIL  build sbtoelf (master)"; rc=1; }

# ---- sbtoelf (legacy cb8a98e3; self-contained aes128/sha1 C, working raw mode) ----
ok=1; mkdir -p "$B/l"
for s in sbtoelf crc crypto aes128 sha1 xorcrypt dbparser elf misc sb sb1; do
  $CC -O2 -std=c99 -fcommon -I"$STUB" -c -o "$B/l/$s.o" "$RBL/$s.c" 2>>"$B/build.log" || ok=0
done
$CC -fcommon -o "$B/sbtoelf_legacy" "$B"/l/*.o 2>>"$B/build.log" || ok=0
[ $ok = 1 ] && log "PASS  build sbtoelf (rockbox cb8a98e3, self-contained crypto)" || { log "FAIL  build sbtoelf (legacy)"; rc=1; }

# ---- sbsecdump (independent decryptor, tomcrypt) ----
if $CC -O2 -std=c99 -Wall -I"$TC/src/headers" -o "$B/sbsecdump" "$H/sbsecdump.c" "$B/librbtomcrypt.a" 2>>"$B/build.log"; then
  log "PASS  build sbsecdump (tomcrypt)"
else log "FAIL  build sbsecdump"; rc=1; fi

# ---- L1 kernel-initramfs harness (real Linux 2.6.31 code) ----
ok=1; mkdir -p "$B/l1"
INC="-I $K -I $LX/include -I $LX -I $LX/lib"
WARN="-std=gnu11 -w"   # the vendored kernel code emits benign signedness warnings; silence for the runner
for s in inftrees inffast inflate infutil; do
  $CC -O2 $WARN $INC -I "$LX/lib/zlib_inflate" -c -o "$B/l1/$s.o" "$LX/lib/zlib_inflate/$s.c" 2>>"$B/build.log" || ok=0
done
$CC -O2 $WARN $INC -c -o "$B/l1/decompress_inflate.o" "$LX/lib/decompress_inflate.c" 2>>"$B/build.log" || ok=0
$CC -O2 $WARN $INC -I "$H" -c -o "$B/l1/initramfs_unit.o" "$H/initramfs_unit.c" 2>>"$B/build.log" || ok=0
$CC -O2 -std=gnu11 -w -I "$H" -c -o "$B/l1/sbx.o" "$H/sbx.c" 2>>"$B/build.log" || ok=0
$CC -O2 -std=gnu11 -w -I "$H" -c -o "$B/l1/harness_main.o" "$H/harness_main.c" 2>>"$B/build.log" || ok=0
$CC -o "$B/initramfs_harness" "$B/l1/harness_main.o" "$B/l1/initramfs_unit.o" "$B/l1/sbx.o" \
   "$B/l1/decompress_inflate.o" "$B/l1/inflate.o" "$B/l1/inftrees.o" "$B/l1/inffast.o" "$B/l1/infutil.o" 2>>"$B/build.log" || ok=0
[ $ok = 1 ] && log "PASS  build initramfs_harness (linux 2.6.31 unpack_to_rootfs + gunzip)" || { log "FAIL  build initramfs_harness"; rc=1; }

echo "BUILD_DIR=$B"
exit $rc

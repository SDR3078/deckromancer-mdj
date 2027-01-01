#!/usr/bin/env python3
"""noinline_check — the player's shared helpers stay out of line (release A59's second step, FINDINGS Addendum 82 §9; DECISIONS Q193:
the efficiency review's eff-06). The review found the same small helpers copied into the player dozens of times (the clock reading five
times over, inlined 73 times) and made 33 of them `__attribute__((noinline,unused)) static`: 7,899 B more room in the add-on, the
program the same (29 simulations identical). Nothing the player does shows it, so this checks the build: in each binary named, each of
the 33 has a function of its own in the symbol table (a local FUNC symbol of that name, or of that name and a compiler suffix such as
.constprop.0), which a `static inline` helper that the compiler inlined everywhere does not have. Before eff-06: 8 of the 33 in the
host build, 16 under ASan+UBSan, 6 in the 32-bit build, 5 in the ARMv5 one. Each file needs its symbol table: the host, ASan+UBSan
and 32-bit players keep theirs; the image's ARMv5 player is stripped at its link, so the ARMv5 leg reads the object file of the
image's own compile of src/mdj_player.c (verify.sh's PLAYER_ARM_C, the flags PLAYER_ARM compiles it with), which that link takes.
Since release A63's second step (DECISIONS Q290, one clock; FINDINGS Addendum 99 §2.4) the four clock readers of the 33 are one function,
mdj_now.h's mdj_now_us, which the list names in their place: 30 names, each still a function of its own in every binary. Since release
A65 mdj_stretch_held_lag is a word for mdj_stretch_lag, which has two readings (Addendum 107 §6): the list names that one. And it has 25 names
more, 55 in all (Addendum 108 §8.2, §9.2).

usage: noinline_check.py BINARY...   prints one line per binary and PASSED, exit 0; or what is missing, exit 1
"""
import struct
import sys

HELPERS = (
    # the clock reader (eff-01: four readers, now_us, mdj_fb_now_us, mdj_rd_mono_us, mdj_link_now_us; one since release A63's second step,
    # DECISIONS Q290: mdj_now.h's, which the beat thread's inline fifth reads too)
    "mdj_now_us",
    # cold helpers (eff-02)
    "mdj_key_set", "mdj_km_num", "mdj_lib_room", "mdj_browse_track", "mdj_browse_field", "mdj_fopen", "mdj_mp3_hdr",
    "mdj_mp3_close", "mdj_out_ioctl", "mdj_input_decode", "mdj_pcm_set_cues", "mdj_thread_start_", "mdj_rd_wait", "mdj_oc_reset",
    # the deck's keylock and transport helpers (eff-03)
    "mdj_stretch_lag", "mdj_stretch_restart", "mdj_kl_ahead", "mdj_pj_move", "mdj_deck_on_stretch", "mdj_snap", "mdj_kl_reset",
    # ... and release A65's: its one stop, and five that the compiler had copied into each of their callers, 1,440 B (Addendum 108)
    "mdj_deck_stop", "mdj_search_step", "mdj_key_shift_set", "mdj_loop_set", "mdj_loop_fraction", "mdj_dip_jump",
    # Pro DJ Link (eff-04)
    "mdj_pl_hdr_ann", "mdj_pl_queue", "mdj_plnet_send", "mdj_sync_peer",
    # the LINK file server (eff-05)
    "mdj_net_until", "mdj_net_write_all", "mdj_net_wait", "mdj_link_sendto",
    # release A65: what was written several times and is one function now ...
    "mdj_net_addr", "mdj_net_nowait", "mdj_kv_put", "mdj_text_put", "pdb_string", "mdj_rec_map", "mdj_rec_open", "mdj_rec_write",
    # ... and helpers that the compiler copied into each of their callers: 56 to 240 B of the image each
    "app_au_failed", "app_ld_room", "app_sync_waits", "mdj_phrase_name", "mdj_anlz_whole_from", "mdj_bc_tempo", "mdj_lib_artwork_path",
    "src_flac_open", "mdj_sync_master_press", "mdj_tclk_rate", "mdj_wave_overview3",
)


def local_funcs(path):
    """the names of the local FUNC symbols of an ELF file (32 or 64 bit, little-endian), a compiler suffix (.isra.0 ...) cut off"""
    with open(path, "rb") as f:
        b = f.read()
    if b[:4] != b"\x7fELF" or b[5] != 1:
        raise SystemExit(f"{path}: not a little-endian ELF file")
    is64 = b[4] == 2
    if is64:
        shoff, = struct.unpack_from("<Q", b, 0x28); shentsize, shnum = struct.unpack_from("<HH", b, 0x3A)
    else:
        shoff, = struct.unpack_from("<I", b, 0x20); shentsize, shnum = struct.unpack_from("<HH", b, 0x2E)
    secs = []
    for i in range(shnum):
        o = shoff + i * shentsize
        if is64:
            _, typ, _, _, off, size, link, _, _, entsize = struct.unpack_from("<IIQQQQIIQQ", b, o)
        else:
            _, typ, _, _, off, size, link, _, _, entsize = struct.unpack_from("<IIIIIIIIII", b, o)
        secs.append((typ, off, size, link, entsize))
    names = set()
    for typ, off, size, link, entsize in secs:
        if typ != 2 or not entsize:                      # SHT_SYMTAB only (the dynamic table names no local function)
            continue
        stroff = secs[link][1]
        for k in range(size // entsize):
            o = off + k * entsize
            if is64:
                st_name, st_info = struct.unpack_from("<IB", b, o)
            else:
                st_name, = struct.unpack_from("<I", b, o); st_info = b[o + 12]
            if st_info >> 4 != 0 or st_info & 15 != 2:   # STB_LOCAL, STT_FUNC
                continue
            e = b.index(b"\0", stroff + st_name)
            names.add(b[stroff + st_name:e].decode("latin-1").split(".")[0])
    return names


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[-1]); return 2
    bad = 0
    for path in argv[1:]:
        got = local_funcs(path)
        missing = [h for h in HELPERS if h not in got]
        if not got:
            print(f"FAIL {path}: no symbol table (a stripped binary cannot show it)"); bad += 1
        elif missing:
            print(f"FAIL {path}: {len(HELPERS) - len(missing)} of the {len(HELPERS)} helpers out of line; inlined away: {', '.join(missing)}"); bad += 1
        else:
            print(f"ok   {path}: all {len(HELPERS)} helpers out of line")
    print("PASSED" if not bad else f"FAILED: {bad} binary(ies)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

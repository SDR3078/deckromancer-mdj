The full soak of the night of 2026-10-11 (FINDINGS Addendum 47), on the tree of Addendum 46, with the real tracks:

soak_60min_report.txt: the judged 60-minute run (player/tests/soak_run.py --minutes 60 --short 60): the track session
(seed 1), 20 min on a FLAC copy, the library session (37 LOADs, 17 USB pulls, [track A's title] served as a FLAC under its .mp3
name), and this time determinism, ASan/UBSan/LSan and ARMv5 under qemu for the full 60 minutes too (the 2026-10-09 run
gave those 10). Its memory-growth line compares two 60-minute runs, so it shows nothing: soak_240min_report.txt does.
soak_60min_screens.png (not in the public copy: it shows the owner's library): the screenshots of that run's library session.
soak_240min_report.txt: the 4-hour run (--minutes 240 --short 10): track and library sessions of 240 minutes, the
memory-growth leg comparing a 10-minute peak with a 240-minute one, and the 32-bit musl player over the 4-hour library
session (17 MB).
soak_breadth_report.txt: 80 one-hour sessions over 32 seeds (player/tests/soak_seeds.py --seeds 3-34 --flac-seeds 3-10
--asan-seeds 3-6): 32 MP3 track hours, 32 library hours, 8 FLAC hours, 4 + 4 hours under ASan/UBSan/LSan.
boot_soak_report.txt: 480 randomised boots of the checker under the box's real BusyBox (seed 2026), each against an
independent model of its policy.
memory_glibc_step.txt: why the glibc host build's library peak is 27 MB over 4 hours and 20 MB over one: a one-time
step from glibc's dynamic mmap threshold, absent on the box's allocator (musl, flat at ~16.5 MB).

Regenerate: python3 -I player/tests/soak_run.py --real DIR --minutes 60   (DIR as verify.sh's MDJ_REAL, made by
player/tests/real_dir.py); soak_seeds.py and boot_soak.py as above.

Memory lines "peak RSS 85 MB": the sim process WITH the self-check's 70 MiB reference decode of [track A's title] loaded (test
scaffolding, host only). The player alone is the "player alone" lines - FINDINGS Addendum 34 has the measurement and
the box's budget (~40 MiB free).

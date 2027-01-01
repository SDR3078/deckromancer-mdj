# The record: how every fact was established

Every change set and every measurement has an addendum, written when it was made and not rewritten since. "FINDINGS Addendum 76", here,
in a comment of the code or anywhere else, is [`docs/record/A076.md`](record/A076.md). What came before the first of them, the original
findings about Gemini's firmware, is [`docs/record/before-A090.md`](record/before-A090.md).

Until release A65 the record was three files, and older texts still name them: `docs/FINDINGS-archive.md` held Addenda 1 to 57,
`docs/FINDINGS-archive-2.md` 58 to 89, and `docs/FINDINGS.md` the original findings and 90 on. What is true now does not stand here but in
the working documents: `docs/SAFETY.md`, `docs/BRINGUP.md`, `docs/HARDWARE-ABI.md`, `docs/DEVELOPING.md`, `docs/RELEASES.md`. How the first
two came to say what they say is in `docs/record/safety-history.md` and `docs/record/bringup-history.md`.

A new addendum is a new file in `docs/record/` and a line at the end of the last table here. "The player" below is the one on the add-on
image. "6g" is test player 6g: a development player, meant for trying on a unit, never cleared.

## Gemini's firmware taken apart, and a first player

| addendum | date | what it is about | what became of it |
|---|---|---|---|
| [1](record/A001.md) | before 2026-10-11 | how the stock app takes in rekordbox data | given up: the player reads the export itself (45 §3) |
| [2](record/A002.md) | before 2026-10-11 | the repacker for Gemini's update file | `firmware/sbv2_pack.py`; its checksums mended in 42 |
| [3](record/A003.md) | before 2026-10-11 | the root filesystem taken out and put back; the roadmap | `firmware/initramfs_rebuild.py` |
| [4](record/A004.md) | before 2026-10-11 | rekordbox's analysis for the stock app | given up (45 §3) |
| [5](record/A005.md) | before 2026-10-11 | cues into the stock app | given up (45 §3) |
| [6](record/A006.md) | before 2026-10-11 | Gemini's updater takes a changed image | holds; what it does check is in 43 |
| [7](record/A007.md) | before 2026-10-11 | a compiler for the unit's processor (zig) | in use; its atomic helpers replaced in 55 |
| [8](record/A008.md) | before 2026-10-11 | a reader of rekordbox's analysis files | a second opinion for the tests (45 §3) |
| [9](record/A009.md) | before 2026-10-11 | the whole export converted | its library reader serves the tests; mended in 18 |
| [10](record/A010.md) | before 2026-10-11 | beat grids into the stock app | given up (45 §3) |
| [11](record/A011.md) | before 2026-10-11 | buttons, lights and jog: Gemini's driver | `docs/HARDWARE-ABI.md`; corrected in 38 and 57 |
| [12](record/A012.md) | before 2026-10-11 | "hello deck", the first player | taken out in 45; its parts became the player |
| [13](record/A013.md) | before 2026-10-11 | the deck and the keylock | in the player; the keylock replaced in 76 |
| [14](record/A014.md) | before 2026-10-11 | waveforms and the browser | in the player |
| [15](record/A015.md) | before 2026-10-11 | what the waveform's colours mean | in the player |
| [16](record/A016.md) | before 2026-10-11 | letters; the lights | in the player; the lights measured in 61 |
| [17](record/A017.md) | 2026-10-08 | a sharper waveform | from the export only: no analysis on the unit (Sander) |
| [18](record/A018.md) | before 2026-10-11 | two faults of the library reader | mended; a third in 58 |
| [19](record/A019.md) | before 2026-10-11 | screen, memory and clock, from the boot code | holds; the clock measured in 59: 454.74 MHz |
| [20](record/A020.md) | before 2026-10-11 | hot cues, memory cues, loops | in the player |
| [21](record/A021.md) | before 2026-10-11 | playlists; the start-up supervisor | in the player; the supervisor is `mdj_checker.sh` |
| [22](record/A022.md) | before 2026-10-11 | the first independent review; `verify.sh` | the gate; its form of today is 101's |
| [23](record/A023.md) | before 2026-10-11 | MP3, the streaming window | in the player |
| [24](record/A024.md) | before 2026-10-11 | an image that boots the player | never flash (43); the add-on instead (50) |
| [25](record/A025.md) | before 2026-10-11 | cues written back to the stick | in the player; safe against a pull since 58 |
| [26](record/A026.md) | before 2026-10-11 | the jog's display, covers, the resampler | in the player |
| [27](record/A027.md) | before 2026-10-11 | MP3 time and the 3-band waveform, on real files | in the player |
| [28](record/A028.md) | before 2026-10-11 | will it run on an MDJ-500? | in the simulator only, to this day |
| [29](record/A029.md) | before 2026-10-11 | the processor's budget | measured again in 54 |
| [30](record/A030.md) | before 2026-10-11 | could an image of ours have bricked the unit? | no; asked again in 38 and 49 |
| [31](record/A031.md) | before 2026-10-11 | rekordbox's My Settings, AUTO CUE | in the player; taken once since 105 |
| [32](record/A032.md) | before 2026-10-11 | the pitch fader | in the player; measured in 61 |
| [33](record/A033.md) | before 2026-10-11 | an hour of random DJing in the simulator | again in 37 and 47 |
| [34](record/A034.md) | before 2026-10-11 | the memory the player takes | again in 54; a maximum since 102 |
| [35](record/A035.md) | before 2026-10-11 | the stick pulled; the first start without a console | in the player |
| [36](record/A036.md) | before 2026-10-11 | WAV, AIFF, FLAC | in the player; damaged files in 102 |
| [37](record/A037.md) | before 2026-10-11 | the hour again: two more gaps | mended |
| [38](record/A038.md) | before 2026-10-11 | the driver's write and ioctl code | `docs/HARDWARE-ABI.md`, SAFETY C5 |
| [39](record/A039.md) | before 2026-10-11 | debugging over the network | `mdj_netd`; a token since 50 |
| [40](record/A040.md) | before 2026-10-11 | a pre-flight that the unit answers itself | in the instrumentation image (44) |
| [41](record/A041.md) | before 2026-10-11 | five faults, one of them a soft brick | mended |
| [42](record/A042.md) | before 2026-10-11 | the start of the unit, end to end | mended; rules in SAFETY A2, A4 |
| [43](record/A043.md) | before 2026-10-11 | the way to a first start of the player | SAFETY §4, the order of flashes |
| [44](record/A044.md) | before 2026-10-11 | the instrumentation image v2 | its image withdrawn; the current one is 58's |

## One tree, the add-on image, the handover

| addendum | date | what it is about | what became of it |
|---|---|---|---|
| [45](record/A045.md) | 2026-10-11 | the project put in order; the no-brick rules | the tree of today; `docs/SAFETY.md` |
| [46](record/A046.md) | 2026-10-11 | the gate with real tracks | part of every release run |
| [47](record/A047.md) | 2026-10-12 | four hours, 80 sessions, 480 starts | all passed; `docs/reports/` |
| [48](record/A048.md) | 2026-10-12 | the chip's fuses read | `tools/mdj_report_check.py`, gate item G2 |
| [49](record/A049.md) | 2026-10-12 | six reviews: can it brick? | step G shelved; SAFETY §4 |
| [50](record/A050.md) | by 2026-10-18 | the add-on image: opt-in by a stick | the design holds (SAFETY E3); its image withdrawn |
| [51](record/A051.md) | by 2026-10-18 | four hot cue buttons, a short sound buffer | in the player; its image withdrawn |
| [52](record/A052.md) | by 2026-10-18 | the scratch, SLIP PAUSE | in the player; its image withdrawn |
| [53](record/A053.md) | by 2026-10-18 | sync between two MDJs, LINK, KEY SHIFT | the sync replaced in 55; its image withdrawn |
| [54](record/A054.md) | by 2026-10-18 | processor and memory, every format | in the player; its image withdrawn |
| [55](record/A055.md) | 2026-10-18 | sync over Pro DJ Link, with CDJs and mixers | a steadier sync in 100; its image withdrawn |
| [56](record/A056.md) | 2026-10-19 | the handover; OneLibrary; Pro DJ Link's file service | both decisions stand; its known fault fixed in 58 |
| [57](record/A057.md) | 2026-10-23 | Gemini's firmware and the export taken apart again | three faults of the player: fixed in 58 |

## The fix release, and the test players on the first unit

| addendum | date | what it is about | what became of it |
|---|---|---|---|
| [58](record/A058.md) | 2026-11-14 | the fix release, nine reviews; the first unit's report | run #16; its v2 image is still the cleared one |
| [59](record/A059.md) | 2026-11-15 | the review rules; the second report: the gate passes | the rules stand (`docs/DEVELOPING.md`) |
| [60](record/A060.md) | 2026-11-15 | the add-on on the first unit: it plays | screen and buttons: 61, 62 |
| [61](record/A061.md) | 2026-11-16 | the first test player; buttons and lights measured | `docs/HARDWARE-ABI.md` |
| [62](record/A062.md) | 2026-11-16 | the third: a steady screen, a stutter; a DJ's review | the stutter mended in 75 |
| [63](record/A063.md) | 2026-11-17 | the fourth: the stutter gone | in A59 |
| [64](record/A064.md) | 2026-11-22 | the fifth: a new keylock; the panel's refresh | in A59 |
| [65](record/A065.md) | 2026-11-23 | 5.1: 26 to 29 pictures a second | in A59 |
| [66](record/A066.md) | 2026-11-24 | 6a: a fast button reader; his nudges recorded | reader and nudge changed in 79 |
| [67](record/A067.md) | 2026-11-26 | a lock on the gate's computer | in force: `tools/gatevm/` |
| [68](record/A068.md) | 2026-11-27 | how a CDJ-2000NXS2 nudges, measured | copied in 79 |
| [69](record/A069.md) | 2026-11-27 | 6b: the CDJ's nudge chosen, blind | in A59 |
| [70](record/A070.md) | 2026-11-27 | how that CDJ spins back, starts and stops | copied in 80 |
| [71](record/A071.md) | 2026-11-27 | why the sound dropped out: the digital output | fixed in 80 |
| [72](record/A072.md) | 2026-11-29 | 6c: no dropout; the knobs | in A59 |
| [73](record/A073.md) | 2026-11-30 | 6d: backspins after far jumps | in A59 |
| [74](record/A074.md) | 2026-11-16 | the third test player's screen: two buffers | in A59; SAFETY D8 |
| [75](record/A075.md) | 2026-11-16 | the fourth: a thread that never slept | in A59 |
| [76](record/A076.md) | 2026-11-22 | the fifth: SoundTouch's keylock | in A59 |
| [77](record/A077.md) | 2026-11-22 | 5.1: the screen at the panel's own pace | in A59 |
| [78](record/A078.md) | 2026-11-23 | 6a: the 1 ms reader | in A59 |
| [79](record/A079.md) | 2026-11-27 | 6b: the nudge | in A59 |
| [80](record/A080.md) | 2026-11-27 | 6c: the dropouts, the backspin, the knobs | in A59 |
| [81](record/A081.md) | 2026-11-29 | 6d: what is decoded first after a jump | in A59 |

## Releases A59 to A64

| addendum | date | what it is about | what became of it |
|---|---|---|---|
| [82](record/A082.md) | 2026-12-01 | release A59 | run #17; withdrawn for A60 |
| [83](record/A083.md) | 2026-12-06 | A59 on the unit; 6e, 6f and 6f2 tried there | in A60 |
| [84](record/A084.md) | 2026-12-03 | 6e: the refresh measured again | in A60 |
| [85](record/A085.md) | 2026-12-04 | 6f: smoother after jumps | in A60 |
| [86](record/A086.md) | 2026-12-06 | 6f2: his rule for it | in A60 |
| [87](record/A087.md) | 2026-12-07 | release A60; the gate on the public copy | run #18; withdrawn for A61 |
| [88](record/A088.md) | 2026-12-10 | the repository made public | brought up to date in 93 and 95 |
| [89](record/A089.md) | 2026-12-10 | room in the test image | in A61 |
| [90](record/A090.md) | 2026-12-11 | 6g: the CDJ's audible pause | in A61 |
| [91](record/A091.md) | 2026-12-12 | 6h: CALL, loops and loads as on a CDJ | in A61 |
| [92](record/A092.md) | 2026-12-13 | release A61 | run #19; withdrawn for A62 |
| [93](record/A093.md) | 2026-12-17 | the public copy at A61 | replaced in 95 |
| [94](record/A094.md) | 2026-12-18 | release A62: three small faults | run #20; withdrawn for A63 |
| [95](record/A095.md) | 2026-12-18 | the public copy at A62 | the public one until the next publication |
| [96](record/A096.md) | 2026-12-18 | 6i: LINK on the MDJ-900 | in A63 |
| [98](record/A098.md) | 2026-12-20 | 6k: a track loads beside the screen | in A63 |
| [99](record/A099.md) | 2026-12-22 | release A63 | run #21; withdrawn for A64, never on a unit |
| [100](record/A100.md) | 2026-12-22 | 6l: a synced deck that holds its tempo | in A64 |
| [101](record/A101.md) | 2026-12-23 | the gate: names, reasons, one check alone | in A64 |
| [102](record/A102.md) | 2026-12-22 | the player against damaged files | in A64 |
| [103](record/A103.md) | 2026-12-22 | the picture book of the screens | in A64 |
| [104](record/A104.md) | 2026-12-22 | names, letters, tracks without analysis | in A64 |
| [105](record/A105.md) | 2026-12-23 | the deck: six faults, seven choices | in A64 |
| [106](record/A106.md) | 2026-12-23 | release A64, the whole | run #22; withdrawn for A65, never on a unit |

## Release A65

| addendum | date | what it is about | what became of it |
|---|---|---|---|
| [107](record/A107.md) | 2026-12-23 | SYNC, hot cues, loops, SLIP and REV on a CDJ, measured beside ours | in A65: all as on the CDJ, Sander decided |
| [108](record/A108.md) | 2026-12-23 | the clean-up of release A65 | in A65 |
| [109](record/A109.md) | 2026-12-25 | memory points and hot cues D to H as a CDJ reads them | in A65 |
| [110](record/A110.md) | 2026-12-26 | release A65, the whole | run #24 |
| [111](record/A111.md) | 2026-12-26 | what goes to the stick is written by a job, and nothing waits for it | in A65 |

Addendum 97 is test player 6j's. That player was set aside (DECISIONS Q282), and its addendum stands in its own tree, not here (Addendum
99 §4).

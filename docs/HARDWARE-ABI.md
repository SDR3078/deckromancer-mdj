# MDJ (cdmpnext) control-surface ABI — reversed from `modexample.ko`

**Source:** `/modexample.ko` in the stock initramfs — the real control driver, mis-named.
`description=CDMP Next Driver`, `author=GCI`, **`license=GPL`**, built `Dec 14 2020 19:50:43`,
`vermagic 2.6.31-626-g602af1c preempt mod_unload modversions ARMv5`. Unstripped (122 funcs,
114 data symbols), so this is authoritative, not inferred.

One driver serves the whole MDJ line: `unit_type_get()` branches on **0x01 / 0x05 / 0x09 / 0x0d** (MDJ-1000 and MDJ-900,
glass or LED-ring hub) and **0x11 / 0x15** (MDJ-600, MDJ-500) for the hub display and the jog. On the MDJ-900/1000 the jog
is a **10-bit absolute sensor read over SSP1** (CS GPIO 69; 1024 counts per sensor turn), on the MDJ-500/600 the i.MX23
**rotary-encoder** block (Addendum 57); the buttons are three resistor ladders on LRADC channel 1 behind a GPIO-switched
mux, the pots/knobs other LRADC channels; VFD + ring LEDs + LCD go over **SPI**; the LCD framebuffer is the
**LCDIF @0xF0030000**.

The module registers **five chrdevs, all named `cdmp_drv`, dynamic majors** (`register_chrdev(0, "cdmp_drv", fops1..5)`);
mdev/udev create the `/dev/*` nodes `cdmp_next` opens. Mapping (by behaviour + printk text):

| chrdev | node (from cdmp_next) | role | read | write | ioctl | mmap |
|---|---|---|---|---|---|---|
| device1 (fops1) | `/dev/keyb` "main drv" | **all inputs** | exactly **43 B** | exactly **14 B** (LED SET mask, CLEAR mask, USB mux) | yes (below) | – |
| device2 (fops2) | `/dev/vfd` | VFD + jog ring LEDs | returns -1 | 4 B (ring LEDs) / 8 B (VFD cmd) / data | – | – |
| device3 (fops3) | `/dev/fbuf` | LCD framebuffer | – | "do not write" | one (0x4004E800, the page flip — Addendum 57) | **yes: the driver's own frame buffer, for any length asked (2026-11-16); the player maps exactly 0x3FC00 (Addendum 74)** |
| device4 (fops4) | "supervisor drv" (`/dev/hid`?) | long-eject status | exactly **4 B** (u32) | reject | – | – |
| device5 (fops5) | `/dev/wheel` | jog (scratch path) | wheel/scratch | reject | – | – |

(`/dev/wheel` vs `/dev/keyb` assignment to device5/device1: both expose the jog; confirm which
node is which major on the unit with `ls -l /dev` + `cat /proc/devices` — one-line check.)

**Every one of the five is SINGLE-OPEN** (Addendum 42, reviewer finding B1). `device1_open` (`.text+0xdc4`) loads a
counter at `.bss+0x14`; nonzero → `mvn r0,#15` = **-EBUSY**; else it stores 1 (and takes a module reference).
`device1_release` (`+0x258`) decrements it. `device2_open`..`device5_open` are the same code on `.bss+0x10`, `+0xc`,
`+0x4`, `+0x0`. So: one process, one descriptor per node, for the life of that descriptor. The stock app opens
`/dev/keyb` once, `O_RDWR` (cdmp_next 0x5e4a8), and does its reads, LED writes and ioctls on it; the player does the
same (`mdj_lights.h`), and shares the `/dev/vfd` descriptor with the jog display code. Consequences: the bring-up
tools (`mdj_input_test`, `mdj_output_test`) cannot run while the player or the stock app holds the node
(`: > /tmp/mdj_hold; killall mdj_player` first, the unit having no `touch`, nor `head`, `sed`, `cut` or `basename`; a
test player pushed over the LAN runs as
`mdj_player.override`: `kill $(pidof mdj_player.override)` — BRINGUP.md); a player left running would
lock the stock app out of its
own panel, so `checker_wrapper.sh` stops any player before it runs the stock loop; reading `/dev/keyb` from a second
program is impossible anyway — which also means nothing can steal the read-and-clear jog/encoder deltas from the app
that owns it. `device1_read` never sleeps (it samples and returns), so `O_NONBLOCK` makes no difference on the unit.

## `/dev/keyb` — the 43-byte input record (`device1_read`, must read exactly 0x2B)
Little-endian, packed. Filled fresh on every read (jog/rotary are **read-and-clear deltas**).

| off | size | field | source fn | notes |
|---|---|---|---|---|
| 0 | 4 | `keys[0]` u32 | `keyboard_read(0)` | **not a bitmask** (Addendum 57): resistor-ladder bank 0 — `0xFFFFFFFF` = no key, else `(bank<<16) \| adc` of the one key down |
| 4 | 4 | `keys[1]` u32 | `keyboard_read(1)` | ladder bank 1 (same encoding) |
| 8 | 4 | `keys[2]` u32 | `keyboard_read(2)` | ladder bank 2 (same encoding) |
| 12 | 4 | `pitch` **int32 −400..+400** | `pitch_pot_read` | pitch fader: 12-bit LRADC → average of 8 → hysteresis (4 counts) → `normalize_range(v, 1, pitch_midValue=1800, 35, 3585)`: 0 within ±90 counts of 1800 (≈ ±2.5 mm of the 100 mm travel), else ±1..±400 linear to the ends. The centre is a compiled-in constant (`pitch_set_mid_value` has no caller) — FINDINGS Addendum 32 |
| 16 | 2 | `rotary_acc` s16 | `rotary_getacc` | **browse encoder** delta since last read |
| 18–29 | 12 | (unassigned) | – | never written: uninitialised kernel-stack bytes, not zero — ignore them (re-read in Addendum 38) |
| 30 | 2 | `eject` u16 | `keyboard_read_eject` | EJECT button: GPIO 21 **level, active-LOW — 0 = pressed** (the driver's own `eject_repeat_poller` counts while it reads 0; cdmp_next raises its eject key on 0). Addendum 42 |
| 32 | 2 | `shift` u16 | `keyboard_read_shift` | SHIFT button: GPIO 49 **level, active-LOW — 0 = held** (cdmp_next @0x5d58c: `orrs` over the two bytes, `moveq r4,#1` into its SHIFT flag). Before Addendum 42 our player read it inverted |
| 34 | 2 | `touch_wheel` u16 | `keyboard_read_touchwheel` | **jog touch sensor**: GPIO 60 — nonzero = touched; cdmp_next raises its touch event (key 117) on nonzero. The `eor r0,#1` is a 3-read delay, not an inversion: after a change the field keeps the old level for 3 reads, then follows the line (Addendum 57) |
| 36 | 1 | `knob2'` u8 | `knob_read(2)` | (duplicate of 39) |
| 37 | 1 | `knob[0]` u8 | `knob_read(0)` | knob/pot 0 (LRADC) |
| 38 | 1 | `knob[1]` u8 | `knob_read(1)` | knob 1 |
| 39 | 1 | `knob[2]` u8 | `knob_read(2)` | knob 2 |
| 40 | 1 | (unassigned) | – | uninitialised, ignore |
| 41 | 2 | `wheel_acc` s16 | `wheel_getacc` | **JOG delta** (encoder ticks since last read; `Cnt` reset to 0 on read) |

**The buttons are resistor ladders, not a GPIO scan** (Addendum 57, from the disassembly; this table said "bitmask"
before, and the player decoded bits until Addendum 58). Three banks share LRADC channel 1 through an external analog mux
(one-hot on GPIO 31/30/72, rotated by `lradc_irq_handler` every 2 ms). `keyboard_read(bank)` reports a key when two
consecutive samples are both ≤ 0xD7E and within 49 counts of each other: the word becomes `adc | bank<<16` and is latched
for 30 ms; otherwise it is `0xFFFFFFFF`. One key per bank at a time; no unit-type branch. EJECT, SHIFT and touch are
separate GPIO fields (offsets 30–34). The stock app decodes each word against per-unit tables of 12 centres per bank with
the test |adc − centre| < 40 + extra counts (extra 0 except 30 at bank 0 2595 and bank 1 2845) and refines the centres
from 32 matches (cdmp_next `FUN_0005d50c`, "./hardAPI/cu.c"). The tables hold 30 positions on 0x01/0x05/0x09/0x0d (11 in
bank 0, 8 in bank 1, 11 in bank 2) and 27 on 0x11/0x15 (11/7/9). The MDJ-900 tables in cdmp_next's data are a starting
point; the real centres come from the unit (BRINGUP §6a).

**The player's decode** (`mdj_keymap.h`, Addendum 58): a key is a bank, an ADC centre and a window, down while its bank's
word is `adc | bank<<16` with |adc − centre| < window (40 by default: the stock app's test at every position the defaults
name), never on `0xFFFFFFFF` or on a word tagged with another bank. The defaults name only the buttons the stock app's
handlers name: HOT1–4 at bank 0 1835, 1585, 1315, 1065; VINYL 0:2095; MASTER TEMPO 0:2345; SLIP 2:2595; and on
0x01/0x05/0x09/0x0d LOOP IN, LOOP OUT, RELOOP at bank 2 805, 1065, 1315. PLAY and CUE are bank 0 and bank 2 at ADC 0 in the
stock app's play control, which is which unknown, so they have no default; 20 positions stay unnamed on every unit type but the
MDJ-900, whose whole panel has been measured (below).
All of it is **UNVERIFIED** until BRINGUP §6a: `mdj_input_test` prints each press as `ladder: bank B adc A down (…)` and
its release as `ladder: bank B released (adc LO..HI while down)`, and `MDJ_KEYMAP.txt` in the stick root names it
(`NAME=Bbank:centre[:window]`, `NAME=-` unmaps, and holds when the unit type's defaults come after the file; a line in the
old `NAME=word:bit` form is ignored and counted in the player's log). Every line the player cannot use is logged with its
line number.
On the MDJ-900 (0x0d measured, 0x05 assumed the same panel) the defaults are the whole panel of the table below, plain and with
SHIFT (the test player's part B: CUE 0:8, PLAY 2:2, BROWSE's push 1:531, BACK 1:1308, REV 0:820, the SEARCH, TRACK SEARCH,
PITCH BEND and AUTO LOOP buttons, and the SHIFT labels' functions; since test player 6i the SOURCE SELECT buttons too, USB 1:1832 and
LINK 1:2336), and since the test player's part C the BROWSE knob turned the
other way (`BROWSE_DIR` -1 by default there: it counts negative turned right, and right is down the list, as on CDJs) and the jog
3840 counts a platter turn (below); `BROWSE_DIR=` and `JOG=` in `MDJ_KEYMAP.txt` still hold over them, in either order. The other
unit types keep the defaults above.

**Measured on the first unit** (an MDJ-900, unit type 0x0d, 2026-11-15; FINDINGS Addendum 60 §4): every ladder button,
pressed once with `mdj_input_test` while the player was held, as the range of ADC readings while it was down: 30
positions, as many as the stock app's tables have for this unit type (11 in bank 0, 8 in bank 1, 11 in bank 2), about
255 counts apart; the player's defaults are all inside their windows, and PLAY and CUE are the two the stock app puts
at ADC 0. SHIFT
and EJECT are their own bits, not ladder positions. The SHIFT labels are printed on the panel; what the stock app does
with them is not taken from it. One unit, one press each: a second unit's centres may differ by a few counts.

The last column is the player's own table for this model (`mdj_keymap.h`, `mdj_900`; since test player C, USB and LINK since 6i): the
key's name and its centre, and the key with SHIFT. Where it names no key for SHIFT: a button that has a SHIFT label does nothing with it; one
without a label does what it does without SHIFT, but a HOT CUE deletes its cue, and CUE does nothing (release A64, DECISIONS Q304).

| button (the panel's label) | bank:ADC while down | the panel's SHIFT label | the player's key; with SHIFT |
|---|---|---|---|
| CUE | 0:6–11 | — | CUE 8 |
| SEARCH (back) | 0:275–281 | SYNC | SEARCH_BACK 278; SYNC |
| TRACK SEARCH (back) | 0:535–555 | TIME | TRACK_SEARCH_BACK 545; TIME_MODE |
| REV (DIRECTION) | 0:797–843 | WAVE | DIR_REVERSE 820; WAVE |
| HOT CUE 4 | 0:1061–1065 | — | HOT4 1065 |
| HOT CUE 3 | 0:1311–1319 | — | HOT3 1315 |
| HOT CUE 2 | 0:1583–1590 | — | HOT2 1585 |
| HOT CUE 1 | 0:1835–1864 | — | HOT1 1835 |
| VINYL (JOG MODE) | 0:2085–2093 | QUANTIZE | VINYL 2095; QUANTIZE |
| KEYLOCK | 0:2334–2344 | AUTO CUE | MASTER_TEMPO 2345; AUTO_CUE |
| PITCH BEND − | 0:2583–2591 | RANGE | PITCH_BEND_DOWN 2587; TEMPO_RANGE |
| BROWSE/SELECT, pushed | 1:530–531 | — | BROWSE_PUSH 531 |
| BACK | 1:1305–1311 | SEARCH WINDOW | BACK 1308 |
| SETTINGS | 1:1577–1583 | — | none |
| SOURCE SELECT USB | 1:1829–1835 | — | USB 1832 |
| MIDI | 1:2085–2089 | — | none |
| LINK | 1:2333–2339 | — | LINK 2336 |
| BPM TAP | 1:2585–2589 | LOCK | none |
| PITCH BEND + | 1:2829–2839 | BPM MODE | PITCH_BEND_UP 2834 |
| PLAY/PAUSE | 2:1–4 | — | PLAY 2 |
| SEARCH (forward) | 2:277–281 | MASTER | SEARCH_FWD 279; MASTER |
| TRACK SEARCH (forward) | 2:535–539 | TEXT | TRACK_SEARCH_FWD 537 |
| LOOP IN | 2:796–803 | /2 | LOOP_IN 805; LOOP_HALF |
| LOOP OUT/ADJUST | 2:1059–1064 | X2 | LOOP_OUT 1065; LOOP_DOUBLE |
| RELOOP/EXIT | 2:1311–1318 | LOOP ROLL | RELOOP 1315; LOOP_ROLL |
| AUTO LOOP 2 | 2:1581–1587 | 1/8 | AUTO_LOOP_2 1584; AUTO_LOOP_1_8 |
| AUTO LOOP 4 | 2:1835–1839 | 1/4 | AUTO_LOOP_4 1837; AUTO_LOOP_1_4 |
| AUTO LOOP 8 | 2:2089–2093 | 1/2 | AUTO_LOOP_8 2091; AUTO_LOOP_1_2 |
| AUTO LOOP 16 | 2:2335–2343 | 1 | AUTO_LOOP_16 2339; AUTO_LOOP_1 |
| SLIP | 2:2585–2589 | — | SLIP 2595 |

Not measured yet: the jog (turn and touch), the BROWSE knob's turn, JOG ADJUST, the FILTER knob, the pitch fader and
the LEDs; the START and STOP TIME knobs were measured in test player 6c's session, below (release A59: FINDINGS Addendum 82 §2). (Gemini's own app, decompiled, reads record byte 36 — the driver's copy of 39,
`knob[2]` — as the FILTER, centred, and bytes 37 (`knob[0]`) and 38 (`knob[1]`) as its start's and stop's times, the raw
byte x 20 ms, in its VINYL mode only and not on unit types 0x11 and 0x15: FINDINGS Addendum 80 §5.1. Test player 6c logs the
three bytes as they change; since its follow-up, DECISIONS Q181, it reads `knob[0]` as the START knob and `knob[1]` as the STOP knob,
as the stock app does: Addendum 80 §10.1. Measured in 6c's session on the first unit (2026-11-29, its raw lines): the START knob moves
byte 37 (`knob[0]`) and the STOP knob byte 38 (`knob[1]`), each from 0 fully left to 254 fully right; byte 39 stayed at 129 in those
lines. Since test player 6d each knob's range is 0-254: Addendum 81 §5.)

**Measured on the same unit, 2026-11-16** (FINDINGS Addendum 61; `mdj_input_test`, then `mdj_output_test`):
- the pitch fader reads −400 at the top, 0 at its centre click and +400 at the bottom (the player's default
  `PITCH=-400:0:400` holds; down is faster, as on CDJs);
- the jog: one full clockwise turn by hand counted +3,822 (a first turn, less carefully, about +3,900); clockwise is
  positive and touch registers while it turns. The player assumed 1,024 a turn on the MDJ-900; since the test player's part C
  it takes 3840, the stock app's own figure (Jog detail);
- the BROWSE knob: turned right, it counts negative (−1, −2, −1, +1 for three clicks); since the test player's part C the
  player turns it round on 0x0d and 0x05 by default (`BROWSE_DIR` -1), so right moves down the list. Turned fast (the third
  test player's session, FINDINGS Addendum 62 §4, its lines read again in Addendum 75: `mdj_input_test` reading the record
  ~60,700 times a second), it also counts the other way: turned right, bursts of +3 to +6 in all, spread over 1–4
  consecutive reads 16–80 µs apart (no hand turns a knob that fast), 16 µs to 20.4 ms after a true count (the longest after
  the last of three slow clicks: the +1 above); a fast right turn of about 0.75 s gave −62 true and +42 false. Turned left,
  one stray −1, 3.3 ms after a +1. The driver adds them all to the delta a read clears; Gemini's own app stays steady on
  fast turns. Since test player 4 the player drops a count against the direction it last took that comes in a read begun
  less than 50 ms after that one (`mdj_rotary.h`).

The LED bits on that unit (type 0x0d), each lit alone, the others cleared, named by Sander. No LED was seen for RELOOP,
SYNC, SHIFT, MASTER, SEARCH, TRACK SEARCH, BPM TAP, BACK or EJECT:

| bit | lights |
|---|---|
| 0 | PLAY |
| 1 | PLAY too (a second signal; no visible difference) |
| 2 | CUE |
| 3 | CUE too (as bit 1 for PLAY) |
| 4 | LOOP IN |
| 5 | LOOP OUT |
| 6 | SOURCE SELECT LINK |
| 7 | VINYL |
| 8 | HOT CUE 4 |
| 9 | HOT CUE 1 |
| 10 | HOT CUE 2 |
| 11 | HOT CUE 3 |
| 12 | KEYLOCK (the player's MASTER TEMPO) |
| 13 | SOURCE SELECT USB |
| 14 | SETTINGS |
| 15 | SOURCE SELECT MIDI |
| 16 | AUTO LOOP 2 |
| 17 | AUTO LOOP 4 |
| 18 | AUTO LOOP 8 |
| 19 | AUTO LOOP 16 |
| 20 | REV |
| 21 | SLIP |
| 22–31 | nothing visible |

### Jog detail
- `wheel_getacc()` → `Cnt` (s16), cleared on read. On 0x01/0x05/0x09/0x0d `Cnt` accumulates the SSP1 sensor's
  10-bit position delta (unwrapped mod 1024, negated, sampled every third TIMER2 interrupt), so one sensor turn is 1024
  counts; on 0x11/0x15 it takes `HW_TIMROT_ROTCOUNT`. Counts per platter turn are measured on the unit (BRINGUP §6a step 4).
  The player's `JOG=` default is 3840 on the MDJ-900 (0x05/0x0d; the test player's part C), 1024 on the MDJ-1000 (0x01/0x09) and
  2048 (Addendum 57's, a guess) on 0x11/0x15. The 3840 is the stock app's own figure: cdmp_next's jog pitch-bend handler scales an
  MDJ-500/600's counts by 3840/140 (140 counts are one turn of their encoder: its jog position wraps there) and takes the
  MDJ-900/1000's as they come, so to the stock app one platter turn of these is 3840 counts — 1024 × 3.75, the sensor geared
  3.75 turns a platter turn. That reading of the code is ours; the first unit's careful hand turn, +3,822, is within 0.5 % of it.
  The stock app takes the MDJ-1000's counts the same way, but the player's 1024 there stays until one is measured.
- At rest: in the third test player's session (2026-11-16) `mdj_input_test` recorded the BROWSE knob for about 12 s (its reads
  2,366,545 to 3,137,789) while nobody touched the platter. The tool prints every record that carries a jog count, a knob count or
  a changed byte: it printed 103, all the knob's, and none carried a jog count or a touch, so the platter at rest counted nothing in
  some 771,000 reads. Since test player 4 a paused deck moves its playhead on any count that is not a VINYL scratch (the frame
  search, FINDINGS Addendum 75 §11), so a platter that counted at rest would be heard there as a short scrub. Not measured: a
  longer stretch at rest, the platter knocked or the unit moved.
- **Scratch mode** (`wheel_getacc_scratch`, 1.9 KB): velocity-weighted algorithm with an
  8-entry `Fifo` (`set_scratch_value(idx 0..7)`, `fifoReadPos/WritePos/fifoFull`), a
  "fastScretch" fast-path, and `rotary_debug`. This is the "scratch feel" source; a
  replacement player can use raw ticks + its own velocity model instead.
- `rotarya/b_irq_handler` (GPIO 12/13 edges) → `rotaryAccumulator` is the browse encoder (offset 16), not the jog
  (Addendum 57).
- Touch sensing = GPIO `TOUCH_WHEEL` (polled; `touchWheelState`, `numTouchWheelState`).

### Pots (LRADC, `pot_init`, `lradc_irq_handler`)
`pitch_pot_read` / `level_pot_read` / `fader_pot_read` with `normalize_value` /
`normalize_range` / `trig_value` (Schmitt-trigger style anti-jitter, `*_TrigCnt`), running
averages (`avg_filter_length_first/second`, `*_acc/*_cnt`). ADC mux (`ADC_mux_init`,
`SetADCmuxState`, `ADCVals1..3`, `extadc_*` over `spi_read_adc48`).

## `/dev/keyb` write — 14 bytes (`device1_write`, must write exactly 0xE; decoded in Addendum 38)
| offset | field | what the driver does |
|---|---|---|
| 0 | u32 SET mask | if nonzero: `leds_set(mask)` = `activeLeds \|= mask; spi_send_leds24(activeLeds)` |
| 4 | u32 CLEAR mask | if nonzero: `leds_clear(mask)` = `activeLeds &= ~mask; spi_send_leds24(activeLeds)` |
| 8 | u32 | not read |
| 12 | s16 USB mux | compared with `prevUsbMuxState` (initially 5); when different: `usb_mux_set(v)`: **1 = MSD** (front socket, the stick), **0 = MIDI** (rear PC socket); GPIO 27, polarity per unit type (MDJ-500/600 inverted). `usb_mux_init` at module load drives GPIO 11 and 27 high and selects MSD. Where the switch sits at reset — while the boot ROM runs, before any of this — is set by the board and unknown; it decides whether the ROM's USB recovery mode can be reached from the rear USB-B socket (Addendum 43). |

So the LEDs are a **set/clear protocol over a 32-bit state**, not a state bitmap, and a record
with 0 in the mux field switches the USB port away from the stick — the player writes 1 there in
every record (`mdj_lights.h`). Only bits 0–23 reach the LED shift register (`spi_send_leds24`); bits 24–31 never light
anything (Addendum 57). Slip-mode blinking is done in-driver (`led_start_slip_blink/stop/adjust`,
`slip_blink_half_period_ms`) by toggling bit 21, which is therefore the SLIP LED on the stock wiring. bit 21 = SLIP.
`slip_blink_handler` toggles it while `slip_blink_is_active`, and `device1_release` does not stop the blink (only F600 or
the handler itself do): one the stock app left running can outlast the takeover until a power cycle (Addendum 58 review
F37).
The player's LED map (`mdj_lights.h`) has SLIP on bit 21 since Addendum 58 (the stock app's SLIP handler sets 0x200000
too) and no LED on bits 24–31; HOT5–HOT8 have none (four pads on every MDJ). Since the test player's part C the table measured
on the MDJ-900 above is its map on unit types 0x0d and 0x05 (`mdj_led_900`, applied once the unit type is known): PLAY 0, CUE 2,
LOOP IN 4, LOOP OUT 5, LINK 6, VINYL 7, HOT CUE 4 8, HOT CUE 1 9, HOT CUE 2 10, HOT CUE 3 11, KEYLOCK 12 (the master tempo),
USB 13, AUTO LOOP 2/4/8/16 16–19, REV 20, SLIP 21; no LED for RELOOP, SYNC, SHIFT or MASTER there; bits 1 and 3, which light
PLAY and CUE too, are left unused, and SETTINGS (14) and MIDI (15) stay dark. The player lights the new ones from its state:
VINYL with the jog mode, REV as its button says (with QUANTIZE the deck turns up to a beat later), the AUTO LOOP button whose loop runs (its own 2–16 beats or, with SHIFT,
1/8–1 beat), and the source's: USB while USB is the source picked or the loaded track is from the own stick, LINK while LINK is picked or
the loaded track is from the other player's, so both when the DJ plays from one and browses the other (solid since test player 6k, DECISIONS
Q283; USB with no library to show too since release A63, Q294: a CDJ's rule). On the other unit types
the bits are still placeholders until a LED walk names them (`LED_NAME=bit` in `MDJ_KEYMAP.txt` sets one, over the unit type's
map in either order).

## `/dev/vfd` write (`device2_write`, unit-type aware) — the jog center display (Addendum 26)
Unit type = `ioctl(/dev/keyb, 0x4004FA00)` return value. Driver codename → model (Addendum 28:
bit 0x04 = no CD drive, bit 0x08 = LED ring instead of the glass, bit 0x10 = small platter):
0x01 MDJ_1000_VFD = MDJ-1000, 0x05 MDJ_750_VFD = MDJ-900, 0x09 MDJ_1000_LED = MDJ-1000,
0x0d MDJ_750_LED = MDJ-900, 0x11 MDJ_500 = MDJ-600 (CD), **0x15 MDJ_250 = MDJ-500** (no hub
display: `/dev/vfd` writes are ignored on 0x11/0x15). Every model has FOUR hot cue buttons (Addendum 51 — the
player's bank reaches E-H); the 900/1000 add three knobs (FILTER, START TIME, STOP TIME) that arrive as `knob[]`; the player uses the last two
since release A59.
- **VFD variants (0x01/0x05)**: an **HT1621** 32x4-segment LCD glass. **8 bytes** =
  `{u16 is_cmd, u16 cmd, u16 addr, u16 nibble}`: `is_cmd` → HT1621 command byte `cmd>>1`, else
  RAM[addr] = nibble. The driver inits the controller on open (clear RAM, BIAS 1/3 4COM, SYS EN,
  TIMER DIS, LCD ON). Glass: two 58-segment rings — ring A (rotating marker) on addresses
  {0,3,4,7,8,11,12,15,16,19,20,23,24,27,28}, ring B (cue marker) on {1,2,5,6,9,10,13,14,17,18,
  21,22,25,26,29}; position p → nibble p/4, bit = (k==14 ? 1-p%4 : k odd ? 3-p%4 : p%4); address
  29 bit 3 = VINYL icon, bit 2 = second icon (touch/slip, confirm on the glass).
- **LED variants (0x09/0x0d)**: **4 bytes** `{u16 led, u8 b2, u8 b3}` — b3==0: clear the ring and
  light LED `led` (0..35, ≥36 = all off); b3!=0: b2 ? light : clear the two VINYL LEDs (ids 0x24/0x25,
  kept across ring writes). How the player uses them: lit in VINYL mode, dark in CDJ mode; since test player 6f (DECISIONS Q203,
  FINDINGS Addendum 85) in VINYL mode they blink, at the other blinking LEDs' rate (250 ms on, 250 ms off, the same clock), while
  a big backspin is not safe yet (the window holds less than 12 s decoded behind the playhead, or its whole behind margin at 96
  and 192 kHz, and reaches neither the track's start nor the active loop's in-point): the same frame, written at most every
  40 ms (the jog display's pace), no new request. The HT1621 glass's VINYL icon (0x01/0x05) follows the mode as before.
- Driver: `mdj_jogring.h` (both variants, CDJ semantics); `mdj_output_test` walks every segment.

## `/dev/fbuf` (`device3`) — LCD
Read again on 2026-11-16 (Gemini's `modexample.ko`, the stock kernel and the stock app; the earlier text here said the
mmap also maps the LCDIF registers, which it never does):
- **The buffer:** at insmod the driver allocates its own frame buffer, 0x40000 B (order-6 pages, contiguous, aligned,
  never freed) and zeroes 0x3FC00 of it: "fb1". `fb0addr` is read from the LCDIF's CUR_BUF at insmod: the kernel
  `/dev/fb0`'s own buffer. Both are RGB565 480x272, stride 960, 0x3FC00 B; the flip changes only the base address.
- **`device3_mmap`** maps physical memory from the start of fb1 for **the length the caller asks, with no check**: the
  mmap offset is ignored and the length compared with nothing. Up to 0x40000 B it is fb1 alone; longer, it maps the
  memory after it, and a length near 1 GB would reach the SoC's registers (OCOTP's fuses, the NAND controllers, POWER,
  the RTC's persistent bits): **the only brick path, and only through the length our own code passes**. The mapping is
  write-back cached (the kernel's default protection), unlike `/dev/fb0`'s write-combined one: reading fb1 is fast, but
  a line read and then written stays in the cache until cleaned (the ARM cacheflush call) before the panel sees it.
  The mmap also re-points NEXT_BUF and `cur_fb_addr` at fb0 when CUR_BUF is not fb0. The LCDIF registers are never
  mapped into user space.
- **The flip, ioctl 0x4004E800** (`device3_ioctl`; its argument is ignored, no vsync wait): `cur_fb_addr` and
  HW_LCDIF_NEXT_BUF go to fb1 if `cur_fb_addr` was fb0, else both to fb0; the controller latches NEXT_BUF at the next
  frame. Any other command on the node prints "unknown ioctl" and returns 0. Release and close reset nothing.
- **The stock app** opens `/dev/fb0` and `/dev/fbuf`, maps each with exactly `mmap(0, 0x3FC00, RW, MAP_SHARED, fd, 0)`,
  draws its 180°-turned frames into the two alternately, fbuf first, flips, and assumes `cur_fb_addr` is fb0 after its
  mmap. It waits for nothing (read on 2026-11-18 for test player 5, FINDINGS Addendum 76 §15): its LCD thread (nice -10)
  draws, flips, then sleeps a fixed `usleep(30000)` and about 0.6 ms more before it draws again (at least ~30.6 ms after
  each flip), and right after some flips it copies the frame on show into the other buffer; it makes no fb0 ioctl and never
  names 0x40044620.
- **The panel's refresh: 18.68 ms (53.5 Hz), measured on the first unit** on 2026-11-22 with the kernel's own wait (below) by
  test player 5 at its start: all twelve waits answered, the first FBIO_WAITFORVSYNC ever run on a unit, with no time-out and
  no kernel message; the ten refreshes counted had a median of 18.68 ms and lay within 3 ms of each other (the rule then
  refused it only for being 2.3 % off the boot stream's figure; that run's log line gave neither their fastest and slowest
  nor the first wait). That is **2.3 % shorter than the boot stream's 19.116 ms** below, unexplained: HW_CLKCTRL_PIX has
  still not been read on a unit, and the clock that timed the waits, the kernel's CLOCK_MONOTONIC, was never compared with
  an outside one (the player waits with the same clock, so what it measured is what it waits). The player uses the measured
  figure (FINDINGS Addendum 77; DECISIONS Q136); the computed one is only a sanity check in its log.
  **Explained since, 2026-12-22 (FINDINGS Addendum 100 §2):** the kernel's clock runs 2.34 % slow. Its system timer counts `clk_32k`, 24 MHz / 750 =
  32,000 Hz, and `mxs_nomatch_timer_init` works out time as if that were 32,768 Hz, so a true second shows as 0.9766 s: 19.116 ms x 0.9766 = 18.67. An
  old log agrees: a unit's uptime went on 747 s in 765 s of the PC's. The panel's refresh is the computed one; every time a unit logs is 2.34 % short.
- **The panel's refresh, computed** (test player 5's reading, FINDINGS Addendum 76 §15):
  - Gemini's LCD bootlet in the boot stream (stage 2, loaded at boot-stream offset 0x3320) sets the pixel clock to the
    24 MHz crystal divided by 3 (HW_CLKCTRL_PIX: DIV = 3, the gate opened; CLKSEQ's BYPASS_PIX set, as the first unit's v2
    report shows) and a frame of 531 x 288 clocks: VDCTRL1 = 288 lines (a VSYNC pulse of 1 line, a vertical wait of 12, 272
    active, 4 of front porch), VDCTRL2's HSYNC period = 531 clocks (a horizontal wait of 43, 480 active), DOTCLK mode, a
    16-bit bus, no interrupt enabled. Nothing changes either afterwards: the kernel's "lms430" entry (272x480, 16 bpp,
    200 ns) is never applied (its `init_panel` only prints the frame buffer's address; the one code that could set the
    pixel clock, `lcdif_set_rate`, would clear BYPASS_PIX, which the unit still has set), and neither `modexample.ko` nor
    the stock rootfs writes the clock controller.
  - So a refresh is 152,928 clocks at 8 MHz: **19.116 ms, 52.3 Hz** (a line 66.4 µs). The tree's earlier 31–32 ms
    (Addenda 74–75, the text below until test player 5) took the 200 ns pixel clock as applied: the same frame at 4.8 MHz.
    The stock app's fixed 30 ms fits 52 Hz (1.6 refreshes); at 31 Hz it would draw into the buffer on show at some phases.
  - Not read on a unit: HW_CLKCTRL_PIX (0x80040060), which the v2 report does not dump. Where in the frame the LCDIF loads
    NEXT_BUF into CUR_BUF (at the VSYNC edge, or at the end of the active lines 4 lines before it) is not known without
    the i.MX23 reference manual's LCDIF chapter, which is not on the development machine.
- **FBIO_WAITFORVSYNC** (0x40044620 = `_IOW('F', 0x20, __u32)`; the stock kernel's Freescale mxsfb driver, `mxsfb_ioctl`
  @0xc08e93d4, read for test player 5): the one refresh-synchronized call in Gemini's whole firmware, and the only ioctl
  `mxsfb_ioctl` knows. On `/dev/fb0` (char 29:0, never `/dev/fbuf`) with a pointer to a readable u32 (read, then ignored):
  it notes the driver's VSYNC count, sets VSYNC_EDGE_IRQ_EN in HW_LCDIF_CTRL1 (its SET address), and returns 10 at once if
  the count already moved; else it sleeps interruptibly until the count changes, at most 10 ticks (HZ 100: 0.1 s), and
  clears the enable on every way out. It answers the ticks left, 1–10 (never 0); -1 with ETIMEDOUT (after 0.1 s, with one
  KERN_ERR line, "wait for vsync timed out", in the kernel log; the console is the serial port, `console=ttySP1`, so
  nothing reaches the LCD), EINTR (a signal; the player's SIGTERM/SIGINT handlers have no SA_RESTART), EINVAL (a NULL or bad
  pointer: no wait) or ENODEV. It holds fb0's `fb_info` mutex while it sleeps. The count is moved by `lcd_irq_handler` on
  IRQ 46 ("fb_irq", requested by `mxsfb_probe`): bit 8 of CTRL1 (VSYNC_EDGE_IRQ) counted, cleared with its CLR address and
  the waiter woken; bit 9 (CUR_FRAME_DONE) cleared and counted, no wake-up; bits 10-11 (underflow, overflow) cleared. Sent to `/dev/fbuf` by mistake it would answer 0 ("unknown ioctl"), to `/dev/keyb`
  0, without waiting. It writes nothing that outlasts the call. **It has never run on a unit as far as our data shows:**
  `46: 0 fb_irq` in every `/proc/interrupts` captured (the first and second reports, the stage-2 diag with the stock app
  running). Probable quirk: nothing has ever cleared the VSYNC status bit, so the first wait may end at once (the i.MX
  LCDIFs latch it whether or not the interrupt is enabled), and so may a wait begun more than a refresh after the last one
  ended; waits made back to back are not affected. The first unit's run (2026-11-22, above) answered two of the four
  unknowns: the interrupt reaches IRQ 46 (all twelve waits answered 1-10) and the period is 18.68 ms. Still unknown: the
  status's latching (the first wait at once?) and the waiter's wake-up latency (how far the ten refreshes spread), which
  that run's log line did not give and test player 5.1's does (FINDINGS Addendum 77). Since then: the first wait ends at once
  (61 us, 92 us), so the status is latched while no wait is armed; at the unit's power-on the wake-ups spread the ten over 2 ms
  (9.13-28.56 and 16.36-21.03 ms) and the same player restarted later took 18.56-18.80 ms. Until test player 6e every wait was
  made at the start, after the normalizing flip and the mapping, with no flip between them. Waits with frames flipped between them (test
  player 6e's retries, in 6e, 6f and 6f2) have run on the unit in three sessions (FINDINGS Addendum 83 §5, §7, §9; corrected in
  release A60's fourth step, which found this line saying they had not): at each of those power-ons the start's measurement was
  refused and retry 1 took the refresh 5.5-5.6 s after the start (6e's: 18.68 ms, ten refreshes 18.62-18.83 ms).
- **Safe use** (Sander's decision of 2026-11-16, DECISIONS Q97, for the next test player): one open of the fixed path,
  checked to be char device 252:0; one mmap of the literal length 0x3FC00 at offset 0, pinned by the brick audit along
  with the flip's number, so that no other length, no computed length and no second mapping can pass the gate; no pan of
  `/dev/fb0` while flipping; no pixel read back without the cache clean; the panel left on fb0 at exit.
- **How the player uses it** (the third test player, FINDINGS Addendum 74; SAFETY D8; `player/src/common/mdj_fb.h`):
  - after its start hand-over check, in place of the pan, and only while it holds `/dev/keyb`, `mdj_fbuf_open` opens the
    fixed path `O_RDWR|O_CLOEXEC`, refuses it unless the device guard passes it and it is char 252:0 and fb0 is the
    kernel's (char 29:0, one page of 480x272 RGB565), flips once, waits at least 100 ms (three refreshes), and maps it once:
    `mmap(NULL, 0x3FC00, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0)`. The wait lets the panel latch the flip, so the mmap's
    resync then finds it on fb0 or re-points it there: from every start (the stock app killed after a flip to either buffer,
    a previous run's pan, a previous run of ours crashed) the record and NEXT_BUF are fb0 after it, and the panel within a
    refresh. Anything refused on the way: the node closed, nothing mapped, the copy to fb0 and its pan as before, and the
    log says why;
  - each frame is drawn whole into the hidden buffer, fb1 on even frames and fb0 on odd ones (it is two frames old), turned
    180 degrees as it is drawn on the units whose panel needs it (0x05 and 0x0d; `ROTATE=` over it), then flipped. The
    frames of RAM of the copy are freed (510 KB less locked);
  - no store reaches a buffer before the settle after the flip that hid it: 40 ms, or, since test player 5 (Sander's
    decision of 2026-11-21, DECISIONS Q130), one refresh + 2 ms when the start measured it and took it. The flip waits for
    nothing and the LCDIF latches it at its next refresh (18.68 ms as measured on the first unit, 19.1 ms by the boot
    stream's figures above; the tree said 31-32 ms until test player 5). The main loop draws only once `mdj_fb_due` says
    so (its gate, 40 ms or 33.3 ms, and `mdj_fb_ready`), and `mdj_fb_backbuf` waits for the rest (the diagnostics'
    screens, the hand-over's last frame);
  - the refresh measured at the start (test player 5, FINDINGS Addendum 76 §15): right after the one mapping, and
    before the audio thread starts, `mdj_fbuf_open` makes FBIO_WAITFORVSYNC on fb0 (its descriptor, a pointer to 0) up to
    12 times back to back, reading the monotonic clock after each, and stops at the first answer that is not 1-10. Taken
    by Sander's rule of 2026-11-22 (DECISIONS Q136, "Trust a clean measurement"; test player 5.1, FINDINGS Addendum 77) when
    all 12 answered and the 10 refreshes after the second wait (the first may end at once, so the interval it starts is
    only part of a refresh) agree closely, the slowest at most 2 ms over the fastest, and lie in the plausible range for
    this panel, every one within 15-25 ms. The 2 ms come from what spreads a measurement: each of the ten is one refresh
    plus the difference of two wake-ups, tens of µs at the player's start; a missed edge, an early return or a clock in
    10 ms ticks puts one of the ten at least 7.5 ms off; and 2 ms is the settle's own margin, so the settle is never shorter
    than any refresh measured. Then a buffer is drawn again one refresh (the median of the ten) + 2 ms after each flip
    (20.7 ms at the first unit's 18.68 ms) and the main loop's gate is 33.3 ms (about 30 frames a second); otherwise 40 ms
    each, as before. The boot stream's 19.116 ms decides nothing: the log shows how far the measurement is from it. (Test
    player 5 took it only within 2 % of 6,372 µs times a divider from 2 to 6, with the ten 10-45 ms and at most 3 ms apart:
    it refused the first unit's 18.68 ms.) Otherwise it is never called: not per frame, not at the hand-back, not in the copy
    (brick_audit.py R9 pins its number, its wrapper and the lines that call it) — but, since test player 6e (FINDINGS Addendum
    84; Sander's decision of 2026-12-01, DECISIONS Q202), when all 12 answered and the rule refused the ten (twice at the
    unit's power-on, the unit still busy with its boot: 9.13-28.56 and 16.36-21.03 ms), the main loop measures again while
    no track plays, 5 s after the start's measurement and every 5 s after a refused retry, one pass a frame right after its
    flip (`mdj_fb_refresh_pass`: at most 3 waits back to back, one refresh counted; its first wait ends at once on the status
    latched since the last wait, or, when that wait ended less than a refresh before, at the next edge, and then 2 waits do),
    ten passes judged as one set by the same rule, a timeout or an error ending the retries for the run; since the independent
    check's fixes (Addendum 84 §9) a pass counts only once the next look finds no track played and no transport key pressed
    since the look before it, and only in the first 5 minutes (Sander's decision of 2026-12-03, DECISIONS Q205): no pass
    begins later than 300 s after the start's measurement, and the pace the screen has then (40 ms) stays for the run. Each
    pass holds the main loop at most two refreshes + 1 ms + a wake-up: at 18.68 ms about 38.5 ms with the unit quiet, about
    47 ms with it busy (its waiter up to 10 ms late, as at power-on). Why one refresh + 2 ms is enough
    whatever point of the frame the LCDIF latches NEXT_BUF at: it latches once a frame at a fixed point and scans a frame
    only between two latches, the flip wrote NEXT_BUF before `flip_us`, so the next latch comes within a refresh after it,
    and from `flip_us` + a refresh on nothing reads the buffer the flip hid (the 2 ms: the measurement's spread, the
    clocks' reads; a sleep ends late, never early; with the ten within 2 ms the median lies within 0.8 ms of their mean,
    which is the true refresh to a tenth of how much later the second wait woke than the twelfth). About 0.22 s at the
    first unit's 18.68 ms (0.1 s when the first wait times out);
  - nothing reads either buffer back, so fb1's write-back cache needs no clean (the ARM926 does not allocate a line on a
    write miss, and no line of fb1 is ever read in): the active loop's tint, which read the frame back, is applied as its
    pixels are written (`mdj_fb_tint_on`, pixel for pixel the same);
  - fb0 is never panned while fb1 is mapped (`mdj_fb_pan` refuses);
  - at every exit of the device path (`app_shutdown`): if fb1 is on show, the frame on show is copied into fb0 (fb1 read
    once, never written again) and flipped; then fb1 is unmapped and the node closed. A crash or a kill leaves a state the
    stock app's own mmap repairs (and our next start's normalization);
  - the log at start: `fb: two buffers: …` or `fb: one buffer, copied to fb0 (the fallback): … not used: WHY`; with the two
    buffers since test player 5 a second line, since test player 5.1 `fb: the panel refreshes every 18.68 ms, 53.5 Hz (10
    refreshes measured A-B ms, at most 2 ms apart and all within 15-25 ms; the first wait N us; a sanity check, not a
    condition: the boot stream's 531x288 clocks at 24 MHz/3 give 19.12 ms, measured 2.3 % faster): a buffer is drawn again
    20.7 ms after the flip that hid it, a frame at most every 33.3 ms`, or `fb: the refresh not taken (10 refreshes measured
    A-B ms, their median M ms: more than 2 ms apart | not all within 15-25 ms; the first wait N us; …): … 40.0 ms …, as
    before` (the fastest, the slowest and the first wait now in every judged line), or `fb: the refresh not measured
    (FBIO_WAITFORVSYNC, wait N of 12: WHY): … 40.0 ms …`; since test player 6e a retry's line, the same words after `fb:
    retry N, S s after the start: ` (taken, or a wait that failed, always, "wait K of a pass's 2 | 3 | 2 or 3"; refused, the
    first three), and, the first 5 minutes past without one taken, `fb: the retries ended S s after the start (DECISIONS Q205):
    the refresh not taken after N retries, none after the first 5 minutes (the last | at the start: 10 refreshes measured A-B
    ms: WHY); drawn again 40.0 ms after each flip`; once a minute and at
    exit: `fb: N flips in S s, F a minute (two buffers[, drawn turned 180 degrees]; the refresh taken at the start: 18.68
    ms, 53.5 Hz; drawn again 20.7 ms after each flip), each frame drawn and flipped: mean X us, max Y us` (or `the refresh
    taken on retry N, S s after the start: …`, `the refresh not taken yet after N retries (at the start | the last: 10
    refreshes measured A-B ms: WHY); drawn again 40.0 ms after each flip`, `the refresh not taken after N retries, none after
    the first 5 minutes (…); …`, `the refresh not measured at the start | on retry
    N, S s after the start (WHY); …`; until test player 6e `the refresh measured at the start: …` and `the refresh not
    taken at the start (…)`), with the flips the driver refused if any.
- **mxs_viim** (found with the driver check, Addendum 74): the stock kernel also has Freescale's "virtual IIM",
  `/dev/mxs_viim` (alias `/dev/mxc_mem`; char 10:63 on the first unit, the first dynamic misc minor), whose mmap maps, uncached,
  its two register resources (DIGCTL and OCOTP, the fuse controller, in Freescale's code) for the length asked. The player
  never names it, and its device guard refuses it whatever path an option gives (SAFETY C1, C4).

A replacement player can use `/dev/fb0` (standard fbdev), with one catch: the stock app draws by flipping between fb0 and
the driver's buffer, and nothing resets that when it is killed, so after a takeover the panel may still be scanning the
driver's buffer. One FBIOPAN_DISPLAY to page 0 points it back at fb0 (Addendum 58: once per run, after the player's start
hand-over check). The pan points NEXT_BUF at fb0 without touching `cur_fb_addr`, so a stock app started later in the same
boot can run one flip out of phase (tearing) until a power cycle (Addendum 58 review G1, SAFETY D1). Never blank it
(SAFETY D1).
- **On the unit** (2026-11-16, FINDINGS Addendum 62): the third test player's one mapping of 0x3FC00 B at offset 0
  came back from the driver as `remap_pfn_range ok vm_start 40060000 vm_end 400a0000`: 0x40000 B, fb1 alone; the
  screen steady.

## ioctls (`device1_ioctl`; every number read from the dispatch tree and its literal pool, Addendum 38)
The argument is a plain VALUE (the stock app's wrappers do `mov r2, r0; ldr r1, =cmd; b ioctl`), except
F500 which takes a pointer.

| cmd | printk / name | what the driver does |
|---|---|---|
| 0x4004DC00 | "saving touch adjustment const: 0x%08X" | RTC PERSISTENT4 = arg (jog-touch calibration, survives reboots) |
| 0x4004DD00 | "read touch adjustment const" | returns RTC PERSISTENT4 |
| 0x4004DE00 | – | HW_AUDIOOUT_DACSRR (0xF0048020) bits 0–12 = arg: the DAC's sample-rate fine tune, not its volume (Addendum 57). The stock app steps it ±1 from 0x1410 to track a USB audio clock ("./MIDI/SoundStream/SoundStreams.c") |
| 0x4004DF00 | `IOCTL_SET_AUDIO_FIX_DAC_ERROR` | HW_AUDIOOUT_CTRL_SET = 0x1F0000 (DMAWAIT_COUNT) — the stock app sends it once after opening the DAC PCM |
| 0x4004E600 | – (ext-mute) | arg == 1 → `extmute_set(1)` → GPIO 15 **low** = **MUTED** (also the module-load state); else `extmute_set(0)` → GPIO 15 high = outputs live. The stock app calls its ext-mute wrapper (cdmp_next `FUN_0005b968`) with 1 at start, 0 when the stream runs, 1 on an xrun; the wrapper issues E600 only when the value differs from its cache (.data 0x2dccbc, 1 at load), so the 1 at start sends nothing: the outputs are muted at the stock app's start only from the driver's load state (AUD-7; Addendum 58's sixth review, critic-5). The 0 and the 1 on an xrun differ from the cache and are sent |
| 0x4004E700 | `IOCTL_SET_RESET_ETH %d` | `reset_eth_set(arg)` |
| 0x4004E900 / EA00 | "long Eject Disabled" / "Enabled" | `longEjectDisabled` (.bss+8, 0 at load = enabled). The long press: `eject_repeat_poller` runs on a 100-unit periodic timer (`timer_schedule_periodicaly(…,100)`), counts consecutive pressed reads, prints "~~ Detected long eject" at 40 (≈ 4 s); `/dev/supervisor` then reads nonzero. cdmp_next disables it only in MIDI mode; our player leaves it as stock (Addendum 42) |
| 0x4004EB00 | `IOCTL_SET_TOUCH %d` | `touch_set(arg)`: GPIO 53 = arg (jog touch sensor; `touch_init` sets 1) |
| 0x4004EC00 | `IOCTL_RESET_SATA_USB_BRIDGE` | `reset_sata_usb_bridge()` |
| 0x4004F000 / F100 | – | `leds_set(arg)` / `leds_clear(arg)` (same as the write record) |
| 0x4004F400 | `IOCTL_SET_USBMUX: %d` | `usb_mux_set(arg)` (same as the write record's field) |
| 0x4004F500 / F600 / F700 | – | `led_start_slip_blink(ptr)` — **reads a 13-byte user struct through the raw pointer**, an integer there oopses the kernel (kernel.panic=1 → reboot) / `led_stop_slip_blink()` / `led_adjust_slip_blink(arg, 10000)` |
| 0x4004FA00 | – | **get unit type** (return value, 7→6): 0x01/0x05 glass hub display, 0x09/0x0d LED ring, 0x11 MDJ-600, 0x15 MDJ-500 |
| 0x4004FB00 | `IOCTL_SET_RECOVERY_MODE: %d` → "!!! recovery mode asserted/deasserted" | writes 2 to HW_RTC_PERSISTENT1_SET/_CLR (bit 1). Despite the driver's wording this is not USB recovery (that is bit 0, FORCE_RECOVERY): bit 1 is **NAND_SECONDARY_BOOT** (IMX23RM Rev.1 p.35-5) — while it is set, a reset boots the **second firmware copy**. The stock updater sets it right before `kobs-ng update -v -0 -d`, waits 1.5 s after, and clears it (cdmp_next 0x7d03c/0x7d058), so a crash mid-write comes back up on copy #1 (Addendum 43). **Never from the player.** Each call printk()s its line, unconditionally. The stock kernel's log ring is 16 KiB: `log_buf_len_setup` copies it with a 0x3fff mask, and the unit's command line has no `log_buf_len=`. The box's BusyBox dmesg reads all of it (SYSLOG_ACTION_SIZE_BUFFER, then READ_ALL). In the stock rootfs only BusyBox and libc call `klogctl`, and nothing clears the ring. In the stock rootfs only `cdmp_next` holds this ioctl's number, in one wrapper (0x5b4d4) that only its two flashers call, each FB00(1) then FB00(0). Since the review of Addendum 58 the add-on checker reads the log once, with a plain `dmesg`, and takes the last `!!! recovery mode ` line: while that is the asserted one, the updater's window is open and it kills nothing (`fb00_window`; its second review, S18: the first round compared the counts of the two lines from two reads, which, after an earlier update whose asserted line had left the ring, read a new update's open window as closed). Read from the code, not yet seen on a unit. |
| 0x4004FC00 | – | returns RTC PERSISTENT1 bit 1 |
| 0x4004FD00 | "audio out tied to GND" (1) / "tied to bias" (0) | HW_AUDIOOUT_ANACTRL HP_HOLD_GND set / cleared |
| 0x4004FE00 | "audio out enabled" (1) / "audio out disabled" (0) | 1: REFCTRL setup, ANACTRL_SET 0x20, **HW_RTC_PERSISTENT0_SET = 0x80000 (bit 19)**, PWRDN_CLR 0x10, 10 ms, PWRDN_CLR 1 — the same PERSISTENT0 bit the stock kernel's `mxs_codec_dac_enable` sets on every boot (Addendum 57; SAFETY C2). 0: PWRDN_SET 1 (headphone off) |

(An earlier version of this table had DF00/E600/EB00/F400/F500–F700/FD00/FE00 wrong; the player's
constants were fixed with it — `player/ledproto_test` pins them.) Hardware regs touched: `0xF0048000`
= HW_AUDIOOUT, `0xF005C000` = HW_RTC (persistent registers), `0xF0010000` = SSP1 (SPI), `0xF0030000` (LCDIF).

The MDJ-900's outputs, from its manual: a line output (RCA, 1.0 ± 0.2 V RMS), a digital output (S/PDIF), USB and
LINK; no headphone output, so listening goes through a mixer (FINDINGS Addendum 62 §7).

## Audio power-up — what the stock app does (`cdmp_next` @0x4b25c, "./stream/OutputStream.c")
1. `snd_pcm_open("hw:1,0")` — **card 1 first**, and it is treated as the DAC: the DAC-error fix and the
   headphone sequencing below happen on it; `snd_pcm_open("hw:0,0")` follows later and is streamed as well
   (the second output). If card 1 is missing the function fails. `mdj_audio.h` picks the DAC card by name
   from `/proc/asound/cards` (dac/adc/devb vs spdif/usb), falls back to card 1 with unknown names, and
   mirrors the other card non-blocking.
2. ioctl **0x4004DF00** (DAC fix); hw params S16_LE, 2 ch, 44100 Hz, period 294 (0x126), 9 periods.
3. A "settle" signal, 64 × 256 frames: 8191 frames of **+32767** then an 8191-frame **linear ramp to 0** (the stock
   buffer's last two frames are never written; the player's copy is one frame later and ends clean — Addendum 57)
   (`(int)(float)((double)(float)i * (-32767.0/8191.0) + 32767.0)`); after the 31st write **0x4004FE00 = 1**
   ("audio out enabled") and **0x4004FD00 = 0** ("tied to bias"). The ext-mute (GPIO 15) is still engaged because the
   driver loaded muted: the app's call with 1 at its start sent nothing (its wrapper's cache already said muted), so it is
   not a mute the app asserts (AUD-7; Addendum 58's sixth review, critic-5).
4. ext-mute **0x4004E600 = 0** once the stream runs; = 1 again on an xrun (`snd_pcm_state == XRUN`), then
   drop/prepare. `mdj_audio.h` does the same (live after 0.3 s of clean output).

Cards, as the stock kernel's own code prints `/proc/asound/cards` (Addendum 57, emulated): ` 0 [mxsevk ]: mxs spdif -
mxs-evk` and ` 1 [EVK ]: mxs adc/dac - MXS EVK` (longnames `mxs-evk (mxs spdif)`, `MXS EVK (mxs adc/dac)`). Card 1 is the
DAC, as the stock app assumes; `mdj_alsa_pick` matches the driver field ("adc/dac") after lower-casing. Device nodes: the stock udev init never replays boot-time events (`udevtrigger` is
commented out), so the player and the checker make a missing `/dev/snd/pcmC?D0p` from
`/sys/class/sound/<name>/dev` (ALSA major 116; pcmC1D0p = 116:48).

## Why this matters for the replacement player
Everything a player needs is behind plain char devices with fixed records:
- **inputs**: `read(/dev/keyb, 43)` at ~200-500 Hz → all buttons, pads, pitch, browse, knobs, touch, jog delta.
- **outputs**: `write(/dev/keyb, 14)` LEDs; `write(/dev/vfd, 4|8..)` ring LEDs + VFD; `/dev/fb0` display.
- **audio**: ALSA (i.MX23 DAC), already used by cdmp_next — card 1 first; plus the DAC-fix / HP power / ext-mute ioctls above, in that order, or the outputs stay muted.
No kernel work needed: the GPL driver stays, `cdmp_next` goes.

**The stock kernel's system calls (FINDINGS Addendum 75).** Its `sys_call_table`, read from the stock vmlinux through its
kallsyms (the firmware review of Addendum 58; `re_work/stock/kernel/syscall_table.txt`, 368 slots), sends 72 slots to
`sys_ni_syscall` (-ENOSYS). Among the calls of 2.6.31's ARM EABI table, 30 are empty there: **ppoll (336), pselect6 (335) and
epoll_pwait (346)**, which ARM wired only in 2.6.32 (with TIF_RESTORE_SIGMASK; the kernel's kallsyms has no `sys_ppoll`, and
`sys_epoll_pwait` is an alias of `sys_ni_syscall`); the calls only the old ABI had (alarm 27, utime 30, signal 48, the old
umount 22, getrlimit 76, select 82); and those of options its configuration leaves out: acct 51, swapon 87 and swapoff 115,
quotactl 131, lookup_dcookie 249, the three pciconfig calls 271–273, the six POSIX message queue calls 274–279, vserver 313,
mbind, get_mempolicy and set_mempolicy 319–321, move_pages 344, kexec_load 347, perf_event_open 364. musl's ppoll takes the old
call 336 for any time before 2038, so on the box it returns -1/ENOSYS at once: the third test player's beat thread waited in
it, never slept, and took ~60 % of the CPU. What the player waits with is there: `_newselect` (142: musl's select on ARM),
`poll` (168), `nanosleep` (162), `clock_nanosleep` (265); and `setpriority` (97). qemu-user implements ppoll on the build
machine's kernel, so no test run under it can see this: `player/tests/syscall_audit.py` checks every traced call against the
table less these 30 since then.

**Networking for debugging (FINDINGS Addendum 39):** the stock kernel has TCP/IP and the USB-Ethernet
drivers built in — `asix` (AX88772/AX88178/AX8817x) and `usbnet`, plus `devpts`/Unix98 ptys — and the
rootfs has `udhcpc`, `zcip`, `nc`, and the LINK port's `smsc9500`/`smscusbnet`. So a replacement player
can debug over the LAN with no kernel change: either the LINK port (comes up as `usb0`→`eth0`) or an
AX88772 dongle on the front USB hub (the MDJ-500 route). `mdj_netd` (`/usr/bin/mdj_netd`, started by the
checker when `MDJ_NET` is on the stick — in the add-on image beside the running stock app) uses this for a
shell, logs, file push and hot-deploy; the first line of the `MDJ_NET` file is its token, and without one it
serves only its beacon and log (Addendum 50).

**The LINK port between two players (FINDINGS Addenda 53, 55):** the player itself uses the port for BEAT SYNC and for
playing from the other player's stick. It takes the lowest-named `eth*`/`usb*` in `/sys/class/net`, sets it UP and — when
nothing gave it an address within 3 s — `169.254.<mac[4]>.<mac[5]>/16` (0 and 255 avoided), all by `SIOC*` ioctls
(running-kernel state). Ports: **UDP 7010** MDJ beacons (72 bytes, little-endian; version 2 since Addendum 55, once a
second and on every change, broadcast and to each known peer: that this is an MDJ, its Pro DJ Link player number, whether
it serves its stick, its track's key and key shift) and the answer to a ping, which A64 and older send once a second; **UDP
50000–50002** Pro DJ Link (below); **TCP 7011** the read-only file service over the stick's
`Contents/` and `PIONEER/` trees (`OPEN`/`READ off len`/`STAT`, text request lines; never the stick root, where `MDJ_NET`
holds the LAN shell's token). `mdj_netd` keeps 7000–7003. Two units on a direct cable need no DHCP:
both are link-local. To be confirmed on the unit: that the LAN9500 negotiates a direct cable (auto-MDIX), and the
throughput of USB stick → LAN9500 → cable → LAN9500 for streaming (an MP3 needs 40 KB/s, a 16-bit FLAC ~100 KB/s).

**Pro DJ Link on the LINK port (FINDINGS Addendum 55):** tempo, phase and the master role travel over the protocol of
Pioneer DJ / AlphaTheta players and mixers, so CDJs and DJMs on the same network share them (`settings.txt` `prolink=0`
takes the player off it). **UDP 50000** presence: the three-stage claim of a player number 1–4 (`player_number=`, or the
lowest free one), keep-alives every 2 s, our number defended by a conflict packet (of two others with one number the one heard first counts, for as
long as it is heard, but a MASTER before one that is none: FINDINGS Addendum 108 §15); **UDP 50001** beats (broadcast on each beat while playing),
the tempo-master request/response and a mixer's sync control and channels on air; **UDP 50002** status, a
CDJ-2000nexus-format record (0x11c bytes) unicast to every device five times a second and at once on a change.
Big-endian; the layouts are Deep Symmetry's public analysis (dysentery), checked against its hardware captures of
CDJ-2000nexus players and a DJM-2000nexus (`player/tests/prolink_test.c`). Newer models rest on the analysis alone, but for a CDJ-2000NXS2's
own software in an emulator, which release A64's player has led and followed (FINDINGS Addendum 107 §4). The sockets are bound without `SO_REUSEADDR` (a second program on the ports is refused
instead of sharing our unicast) and ask for kernel receive times (`SO_TIMESTAMPNS`; refused, the read time is used and
counted). Nothing a packet says reaches anything persistent; nothing is offered to browse (no dbserver or NFS service).

**Who loads it (FINDINGS Addendum 35):** the stock app itself — `cdmp_next` runs `insmod
/modexample.ko` and `mknod /dev/keyb c 254 0`, `/dev/vfd c 253 0`, `/dev/fbuf c 252 0`,
`/dev/wheel c 250 0` at start (`cdmp_supervisor` makes `/dev/supervisor c 251 0`); no init script
does. The five `register_chrdev(0, "cdmp_drv", …)` calls get the dynamic majors 254 downwards in
registration order (device1 keyb … device5 wheel), which is what those numbers are. The replacement
checker performs the same `insmod` + `mknod`s before starting the player. `/proc/devices` on the
unit (in the diagnostics dump) confirms the mapping.

**The disk scheduler is CFQ** (the `dmesg` of the first unit, 2026-12-26: `io scheduler cfq registered (default)`). For a thread that
has set no priority of its own for the disk it goes by the nice that this has at its first request, and keeps to that (read in the
unit's kernel, `cfq_init_prio_data` at c08c0530; not measured). So the save's job sets its nice before it asks for anything (FINDINGS
Addendum 111). The decoder asks first right after a load, when it hurries: at -5.

**A second mount of a partition must be as read-only as the one that is still in use** (`get_sb_bdev` at c07bbda0: EBUSY else). The old
one is in use as long as a file of it is open, also when its mount has been taken away (`umount -l`, below).

## Confirm on the unit (minutes, via the instrumentation image)
1. `ls -l /dev/keyb /dev/vfd /dev/wheel /dev/hid /dev/fbuf; cat /proc/devices` → node↔device map.
2. `dd if=/dev/keyb bs=43 count=1 | xxd` while pressing buttons/moving jog → confirm layout and each key's ladder value
   (bank and ADC code: the words are not bits).
3. the LED walk (`mdj_output_test` / MDJ_DIAG): one 14-byte record per bit, SET = 1<<bit, CLEAR = ~SET, mux = 1 → which LED each bit lights (never a record with 0 in the mux field: that switches the USB port away from the stick).

## The long-EJECT reaction: `cdmp_supervisor` (Addendum 42, disassembled — 6.9 KB, main @0x8630)
`mknod /dev/supervisor c 251 0`, open it (retried every 100 ms), `nice(20)`, then read 4 bytes every 500 ms. When the
value is nonzero (a long EJECT): `system("killall cdmp_next")`, `system("umount -l /tmp/0")`, then open `/dev/sr0`
(O_NONBLOCK) and `ioctl(CDROMEJECT)`, **retried every 100 ms until it succeeds**; after a success it creates `boot.ini`
in its cwd (which makes the next cdmp_next skip its driver-init table), runs `cdmp_next &` and renices it, sleeps 10 s
and goes back to reading. On an MDJ there is no `/dev/sr0`: the eject never succeeds, so after the first long EJECT the
supervisor loops in that retry forever (printing to the console) — a long EJECT works once per boot, and only as
"kill the app" (the checker loop restarts it). Under our player: `killall cdmp_next` matches nothing, and the `umount -l
/tmp/0` detaches the stick from under it — the player sees its mount point is no longer a mount point with the device
still present and mounts it again (app_stick.h `app_stick_remount`). And it is why the player's SHIFT+EJECT hatch
hands over only when the buttons come UP (mdj_hatch.h): handing over at 3 s with EJECT still held would let the
long-EJECT fire ~1 s later, and the supervisor's `killall cdmp_next` would hit the stock app as it starts (the second
review's finding B2).

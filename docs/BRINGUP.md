# MDJ bring-up checklist (MDJ-900 first)

The whole MDJ line (500/600/900/1000) is one `cdmpnext` / i.MX23 platform, and Gemini ships one "MDJ Series 6.10" update
(`cdmpnext_update_6.10.gci`) for all of it — so the firmware we reverse-engineered and the tooling apply to every model; the kernel, the
driver and the stock app branch on a hardware strap at run time. **The first units are a pair of MDJ-900** (§6a): both run the add-on since
2026-12-18. The USB-stick route works on every model; the 900 also has the LINK port, which is the LAN shell's natural home.

> **What happened on the first units, step by step, is in `docs/record/bringup-history.md`.** Use the docs of this tree only, not the
> BRINGUP inside the older `mdj_instrument_v2_bundle.zip`, which predates all this.

> **"Send me" in these steps is said to Sander, about his own units.** A report from anybody else helps as much, but never its whole folder:
> that holds Gemini's firmware. The public copy's `CONTRIBUTING.md` says what to send.

> **Before anything else on a new unit: read its "Current version" (§1 step 1).** SHIFT + USB shows it, as the top line of the update list,
> only while a stick in the unit holds, in its root, a file whose name contains `cdmpnext_update` and `.gci`; without one nothing appears.
> Use a stick holding only the stock `cdmpnext_update_6.10.gci`: power on with that stick alone in the unit, then press SHIFT + USB. If it
> says 6.10, press BACK and carry on with §2; if it is older, §1 (that list's SELECT is §1's flash). If it says anything newer, press BACK
> and STOP: every image here is built on 6.10 and verified against it, and a newer stock is not something to flash over blind — report the
> version and we look at Gemini's file for it first.

## 0. Recovery safety net and flash rules (read before ANY flash, stock included)
- **Flash only what `docs/RELEASES.md` lists as STOCK or CLEARED**, and only at its step here. Check the file's sha256 on the PC first
  (`sha256sum FILE` / PowerShell `Get-FileHash FILE`).
- **Keep the stock `cdmpnext_update_6.10.gci` on your PC.** This is your un-brick image: re-flashing it restores the unit to stock.
  Gemini's downloads page (geminisound.com/pages/downloads) has it as the "MDJ Series 6.10 Update". Check that it is the same file: sha256
  `d0983e3f34da41b7f80fc0355935639f7144dc7366fe0973eec08c24844ab630`, 11,672,096 bytes.
- **The file name matters.** The updater only lists files whose name contains `cdmpnext_update` and `.gci` (in the stick root, at most 9:
  with 10 or more it offers none), and passes the name to a shell command — so name it exactly **`cdmpnext_update_6.10.gci`**: no spaces, no
  "(1)" from a duplicate download. **FAT32** stick. Keep stock and custom on separate sticks (same filename). **Put nothing else in the
  flashing stick's root** (an empty `MDJ_STOCK` excepted, next point): the updater's match isn't anchored (a
  `cdmpnext_update_6.10.gci.sha256` would be listed too), its list shows only a part of the name (`New Update (6.10)`), and nothing asks
  again: SELECT starts the update at once.
- **Never update while a stick carrying `MDJ_PLAYER` or `MDJ_DEBUG` is in the unit (a hub included), and never put a `cdmpnext_update…` file
  on such a stick** (Addendum 57). At power-on the checker looks at every stick: `MDJ_PLAYER` on any of them starts the takeover, which
  stops the stock app, and `MDJ_DEBUG` starts the report, which reads the NAND. A stop between the updater setting the "boot the second
  copy" flag (before kobs-ng even checks the file) and clearing it 1.5 s after kobs-ng ends leaves the flag set. Since Addendum 58 the
  takeover first looks for a running update (a `kobs-ng`, or the driver's "recovery mode asserted" as the last such line in the kernel log)
  and then stops nothing, but it cannot see an update that starts in the instant it stops the app, nor a line the kernel's 16 KiB log has
  overwritten since. And that the kernel log check works on the unit is unverified until the unit's dmesg has been read during a stock
  update, which no step here does. The rule stands as it is. Power on with the flashing stick alone: the update file and, with the add-on
  installed, an empty `MDJ_STOCK` (it keeps that boot stock whatever else is plugged in) — nothing else.
- **No computer on the rear USB-B port while a stick carrying `MDJ_PLAYER` is in the unit** (Addendum 58's second review). The stock app has
  a second updater: in MIDI/HID mode a computer that speaks the stock app's HID protocol can send it an update file over that port, and it
  flashes it with no confirmation on the unit. The takeover could stop the stock app in the middle of that, as above. Unplug the USB-B cable
  before you put the `MDJ_PLAYER` stick in, and pull the stick before you use the unit with a computer. The LINK port and Pro DJ Link (§6b)
  are not affected.
- **What the updater really does (Addendum 43).** SHIFT + USB shows the list, and SELECT starts the update: "Updating…", then "Update OK",
  then "Please Power Off" — it does **not** reboot by itself. Before writing anything it checks the file's header, its command checksums and
  its whole-file SHA-1; a damaged file is refused and the flash is left untouched. (There is no signature, and the per-LOAD CRCs are checked
  only by the boot ROM.) Then it rewrites only the **primary** firmware copy, and then the table that points at both copies (the LDLB, block
  by block, same content); the second copy is never touched by updates. While it writes, it sets the chip's "boot the second copy" flag, so
  a crash mid-write restarts on that copy — which helps only if that copy holds a working firmware (unknown until the v2 report), and after
  a mains power cut only if the flag survives the cut (also unknown). **"Update OK" is shown even when the file was refused**, so it proves
  nothing on its own.
- **During "Updating…": stable power, hands off.** Don't switch off, don't pull the stick (the updater reads the file from the stick while
  it writes). Power off only once "Please Power Off" appears. This is the one window in which ANY update — Gemini's own included — can
  damage the boot copy.
- **Taking the add-on off again, for good.** This is a flash of Gemini's own file, by every rule above:
  1. On the PC: a FAT32 stick with two things in its root and nothing else: Gemini's own `cdmpnext_update_6.10.gci`, its sha256 checked, and
     an empty file or folder named `MDJ_STOCK`.
  2. The unit off, every other stick out, no computer on the rear USB-B port. Put that stick in and power on: Gemini's software starts. If it
     asks "Perform indexing now?", answer **No**.
  3. Hold **SHIFT** and press **USB**. The list's top line says "Current version: 6.10", for the add-on carries the same number, and below it
     stands "New Update (6.10)". If it says anything else, press **BACK** and stop. As in §1, don't scroll the list and don't press EJECT.
     If no list appears, the unit has not found the file: switch off, and look on the PC whether it stands in the stick's root, under
     exactly that name.
  4. Press **SELECT** (on an MDJ-900 a push on the BROWSE knob). That is the confirmation: the update starts at once. (§1's "BACK, never
     SELECT" is for a unit that has nothing of ours on it.)
  5. Hands off until "Please Power Off" appears. Before that the screen says "Updating…" and, for a second, "Update OK". With our image this
     took about a minute on the first unit (Addendum 110 §9); if it takes longer, wait. Then power off and take the stick out. If it said
     "ERR E-1001 Bad Update" in place of "Update OK", it could not open the file and has written nothing: begin again at 1.
  6. The proof, for neither the version number nor "Update OK" is one: power on with an `MDJ_PLAYER` stick that has started the player on this
     unit before. Gemini's software starts now, not the player. Do it twice: a slow stick can do the same once (§5). If it asks "Perform
     indexing now?" of that stick, answer **No**. If the player starts, the file was not written and the add-on is still there. Nothing is
     lost: check the sha256 and begin again at 1.

  No unit has gone this way yet. The same updater has put one of our images over another on both units.

  The same steps take §2's report image off a unit that never had the add-on. There the proof is another one: do §3 once more, and no new
  folder appears in `MDJ_DEBUG`.

## 1. Bring the unit to stock 6.10 (only if it isn't already)
1. **Read "Current version".** The stock app shows it only as the top line of its update list, and that list appears only when the stick in
   the unit holds, in its root, a file whose name contains `cdmpnext_update` and `.gci`. Without one, SHIFT + USB shows nothing (the first
   unit: FINDINGS Addendum 58 §18). So:
   - prepare a FAT32 stick holding only the stock `cdmpnext_update_6.10.gci`, its sha256 checked on your PC (§0);
   - with the unit off and no other stick in it, put that stick in and power on: should this step turn into the flash below, the stick is
     then alone in the unit from power-on, as §0 and SAFETY F1 want. If the stock app asks "Perform indexing now?", answer **No**;
   - hold **SHIFT** and press **USB**: the list's top line reads **"Current version: …"**, and below it "New Update (6.10)". Write the
     version down;
   - touch nothing else on that screen: **don't scroll the list** (moving up past its first entry hits a stock bug: most likely the stock
     app crashes and its keep-alive restarts it) and **don't press EJECT**.

   Then:
   - **6.10** already → press **BACK**, never SELECT, and take the stick out: skip this step (re-flashing the same version adds a write
     window and proves nothing you could see). A unit with our add-on says 6.10 too: to take that off again, go by the end of §0.
   - **Older** → this list is this step's flash: **SELECT** applies "New Update (6.10)", the unmodified stock file, by every rule of §0 (the
     stick has been alone in the unit since power-on). It runs the older version's own updater, which this project has not analysed; on the
     first unit, 6.6's flashed 6.10. Afterwards "Current version" must read 6.10 (read it the same way, then BACK): that change is your
     proof the flash worked.
   - **Newer than 6.10** → press **BACK**, take the stick out, and stop and tell me: everything here was analysed on 6.10.

## 2. Flash the instrumentation image v2 (`mdj_instrument_v2.gci`)
- **Where the file comes from:** it is not handed out, for it holds Gemini's firmware. Build it from your own copy of Gemini's file (§0), on
  a PC with Ubuntu 24.04 (x86-64; a virtual machine will do), in the folder of this repository: `sudo bash setup.sh` once, then
  `release/build_images.sh cdmpnext_update_6.10.gci ../images` (`../images` is a folder that is not there yet). That makes both images, this
  one and §5's, and says of each whether it is the pinned one to the byte. `tools/mdj_report_check.py` (§3) runs on that PC too: it needs
  Python modules that `setup.sh` installs. (Sander has both images with the release.)
- Check the file on your PC first: sha256 `e4af1e2f3e9c4b9ff776ab44ee603316a81d496a2d30f41a01d777d81f9b4aaa`, 11,672,096 bytes (the stock
  size): Addendum 58's v2, with the logger and the probe the first unit's report asked for and the current checker as its dry-run target.
  Withdrawn, don't flash them: `ee97e38a…` and `d99cfa89…`, the earlier v2 builds (the first was on the first unit from 2026-11-07 to
  2026-11-15). "The new instrumentation image" below is this one.
- Copy it to a FAT32 stick and rename **the copy on the stick** to **`cdmpnext_update_6.10.gci`** (on the PC that name stays the stock
  file's). Then SHIFT + USB → Update, all the rules of §0. Power off at "Please Power Off" and take that stick out.
- Why it's low-risk: it is the stock image with **only** a background logger appended to `/etc/rc.d/rc.local` plus three added files (the
  same three as v1). Kernel, bootlets, `cdmp_next`, inittab, rcS and BusyBox are byte-identical to stock (checked four independent ways,
  Addendum 44 §4). The logger is a backgrounded child of rc.local: it boots iff stock boots, and reflashing stock removes it.

## 3. Capture the report
1. Prepare a **separate, empty FAT32 stick** with a folder named exactly **`MDJ_DEBUG`** in its root (nothing else on it; at least 1 GB: the
   copy of the boot partition needs 256 MiB free, and is skipped without it). **Never put an update file on this stick, and never start an
   update while it's in:** an update running during a report shares the unit's RAM and NAND with it.
2. Insert it, then power on. If the stock app asks "Perform indexing now?", answer **No**.
3. **Hands off for 10 minutes**: no EJECT, no USB button, don't pull or swap the stick, don't load tracks. The report takes about 2–4
   minutes and nothing on the screen shows it (the first unit's second report, with the 100 MiB copy of the boot partition, ended at 170 s
   of uptime; its first, without it, at 75 s). (EJECT during the report makes the stock app reload the USB stack because the stick is busy:
   the report would be cut short.)
4. Power off. On your PC open **`MDJ_DEBUG/1/`**: `DONE.txt` must be there (if not, the report was cut short — power on again with the same
   stick; the next report goes to `MDJ_DEBUG/2/`, nothing is overwritten). **If the unit restarts or freezes while the report stick is in,
   pull the stick and power-cycle:** without the stick the logger does nothing. Then send me what's on the stick.
5. Run `python3 tools/mdj_report_check.py MDJ_DEBUG/1 --stock cdmpnext_update_6.10.gci` — it prints the Addendum 43 §4.3 gate item by item —
   and send me the whole folder (~130 MB: `mtd0_boot.bin` is the 100 MiB boot partition, 104,857,600 bytes, and `fw_copy0.sb` /
   `fw_copy1.sb` the two firmware copies, ~11.6 MB each; ~105 MB when the copies were skipped for RAM, as on the first unit, and the PC cuts
   them out of `mtd0_boot.bin`; FINDINGS Addendum 58 §18; the new image's `kparams.txt` and six more `regs.txt` lines add about 1 KB). Its
   `fuses` section decodes the OTP fuse words by the reference manual: whether USB recovery is fused off, which images the ROM accepts, the
   USB IDs it shows in recovery mode (Addendum 48).

What is in the folder (Addendum 44 §2): `report.txt` (each step with its uptime), system info (`dmesg.txt`, `syslog*.txt`, `mtd.txt`,
`sysinfo.txt`, `mounts.txt`, `ps.txt`, `dev.txt`...), `regs.txt` (13 registers, read only: the unit type, the ROM's persistent boot bits,
the boot fuses; 19 in the new instrumentation image, whose six more are the clock controller's: `CLKCTRL_PLLCTRL0`, `CLKCTRL_CPU`,
`CLKCTRL_HBUS`, `CLKCTRL_EMI`, `CLKCTRL_FRAC` and `CLKCTRL_CLKSEQ`, from which the PC derives the CPU, AHB (system bus) and EMI (memory)
clocks; the fourth round, on Sander's decision of 2026-11-12 that the report reads the CPU clock: FINDINGS Addendum 58 §18), in the new
image `kparams.txt` (one line per kernel setting, `<path> <value>` or `<path> missing`: cpu0's CPU frequency, governor and available
frequencies; three memory write-back settings, `dirty_ratio`, `dirty_background_ratio` and `dirty_expire_centisecs`; seven scheduler
settings, four of which the stock kernel does not have, so they read `missing`; then the two kinds of line of `/proc/timer_list` that say
whether high-resolution timers are on. Two files the report does not read: `cpuinfo_cur_freq` and `/proc/sys/vm/dirty_writeback_centisecs`,
whose reads on the stock kernel do more than read — the second re-arms the kernel's periodic write-back timer — so Sander dropped both on
2026-11-13: FINDINGS Addendum 58 §18, §19), `kobs_dump.txt` (the NAND boot structures: where both copies are, bad blocks), `mem.txt` (free
RAM and the stock app's memory), `probe.txt` + `checker_syntax.txt` + `checker_dryrun.txt` (the player pre-flight of Addendum 40),
`fw_copy1.sb` / `fw_copy0.sb` (the copies as the boot ROM reads them, verified on the unit — skipped with the reason in `report.txt` if RAM
is short; then the PC cuts them out of `mtd0_boot.bin`), `mtd0_boot.bin`, `md5.txt`, `mem_end.txt` and `dmesg_end.txt` (memory and kernel
messages after the reads: the first measurement of the 100 MiB read, FINDINGS Addendum 58 §18), `DONE.txt`.

### 3a. The player pre-flight is part of the report (Addendum 40)
- `probe.txt` — does a binary built with the player's toolchain run on your box's 2.6.31 kernel? Every line should say `OK` but
  `sched_fifo`, which says `WARN` on the unit, as expected (Sander's decision, 2026-11-13): the probe's C library (musl, from zig) cannot
  read the scheduling policy back on any kernel, so the line says only what the kernel answered to the request the player's audio thread
  makes, SCHED_FIFO at priority 50. In the new instrumentation image `sched_fifo WARN kernel accepted SCHED_FIFO prio 50; policy can't be
  read back (sched_getscheduler=-1: a stub in the C library)` means the kernel granted it, so the player's audio thread can run real-time;
  `sched_fifo WARN denied (errno N): …` means it refused, and the player still runs, its audio thread not real-time (xruns possible under
  load). G5 accepts either. In the new instrumentation image its `malloc_2mb` line allocates 2 MiB and touches every page, so a FAIL there
  means the allocation failed or its pages did not read back. Memory is measured in `mem.txt`. The new image's probe links the player's own
  atomic helpers, `atomics_mt.c` (Sander's decision, 2026-11-13), and its handshake is the player's own acquire loads and release stores
  (his decision at the ninth review's triage, 2026-11-13): on the unit each release store calls the kernel's compare-and-swap helper, once a
  round in each thread, and its `malloc_2mb` calls it once more, through zig's allocator. Its OK line, `ring_barrier OK 500 lockstep
  acquire/release handshakes, no torn buffer, in N ms`, shows that the probe starts, runs and joins its second thread, which needs the
  kernel's helper page (musl calls it, its barrier among it on the unit's CPU), that the player's own acquire and release helpers return in
  both threads every round, the kernel's compare-and-swap among them, and that the 500 rounds complete with each buffer whole, in N ms; on
  one core it cannot show that anything is ordered (FINDINGS Addendum 58 §19). N is the time the 500 rounds took: about 600 ms by the model
  if the unit's sleeps end on time (twice that if every round waits twice), 5,000–10,000 ms were its wake-ups tied to its 10 ms tick (an
  estimate, not measured on a unit; the line is that measurement). In the new instrumentation image those waits sleep 1 ms (a brief sleep in
  place of stepping aside: Sander's "lets go!" of 2026-11-07, DECISIONS W9; the 1 ms is the round's) and the ring runs 500 rounds (his
  decision of 2026-11-13, DECISIONS Q38, so that even wake-ups tied to the unit's 10 ms tick would finish under the 30 s watchdog), the
  probe should take about a second (the second report: the ring's 500 rounds in 797 ms; about 5–10 s with tick-bound wake-ups), a probe
  stopped by its watchdog says in which check, and in `ring_barrier` after how many of its 500 rounds, and a torn buffer reads `ring_barrier
  FAIL torn buffer in round N of 500`, after which the probe goes on. In that image `DONE.txt`'s first line is "mdj_instrument v2 (FINDINGS
  Addendum 58)", and `report.txt`'s first line carries it after the uptime.
- `checker_syntax.txt` + `checker_dryrun.txt` — your box's real BusyBox shell parsing our startup script and its wrapper, and printing the
  decision it *would* make, touching nothing ("player (baked): MISSING" is expected on the instrument image). If both are clean, the rest of
  the gate decides what comes next (`docs/SAFETY.md` §4 steps 3–5). The dry run checks the parse and the first decisions, not a full boot:
  the checker it runs exits before udevtrigger, the module loads and the stick. It is the very checker the add-on image runs (Addendum 50
  §6), so a clean dry run here is the on-box parse check for §5.

## 4. After the report: the gate
`tools/mdj_report_check.py` ends with the gate of `docs/SAFETY.md` §4 step 3: the ROM's boot bits clear, copy #1 valid, recovery not fused
off, no unexpected bad blocks, memory headroom measured, probe and dry run clean. Every item must say PASS; UNKNOWN and NO DATA count as
FAIL. Send me the folder either way. What comes next (SAFETY §4, revised by Addendum 50): the add-on image (§5), which needs no serial
header first. Step G (deliberately booting copy #1, entering USB recovery) is shelved: as planned it could strand the unit. F stays an
optional backstop.

The boot bits line stops the gate on any set bit of HW_RTC_PERSISTENT1. If it shows exactly `0x80000000` (bit 31, "undocumented for the
i.MX23 ROM"), stop all the same and send the report: the stock kernel's restart path sets that bit before every software reboot (Addendum
57), so it means the unit was restarted by software (a reboot or a kernel panic) at some time while the RTC kept its power, and what comes
next is decided then.

The recovery line, G2, reads one of three ways:
- **PASS**: the recovery fuse (DISABLE_RECOVERY_MODE, bit 2 of OCOTP ROM0) is not blown, no fuse bit the manual reserves is blown, and the
  reads look right (an i.MX23, the OCOTP version the manual gives).
- **FAIL**: the recovery fuse is blown. The ROM powers the chip down on every way into USB recovery: F is required.
- **UNKNOWN**: a reserved bit is blown, or a read is missing or doesn't look right. It counts as FAIL. A PASS says only that the fuse allows
  recovery. Getting into it still needs the USB switch on the rear socket at reset and a way in (SAFETY §2, way back 4). `regs.txt` has no
  checksum: the checker refuses any line that isn't exactly what the logger writes, and anything that later relies on G2 starts by
  confirming it on a second report (power on once more with the report stick: it goes to `MDJ_DEBUG/2/`).

G1 says copy #1 is a valid stream as kobs-ng reads it, with both copies of the boot structures in agreement. It can't say whether the ROM's
own secondary boot would load it with this chip's key, or what that firmware does once it runs; the checker prints whether copy #1 is the
stock 6.10 file, which settles the key question. Copy #1's place must be sane too: both copies' "available" sizes equal, but in one layout,
exactly the first unit's factory one (copy #0 at 0x300000 and copy #1 at 0x1580000, kobs-ng's places for a 40 MiB boot area) in a boot
partition of exactly that unit's 100 MiB (Sander's decisions, 2026-11-07 and 13), which the checker names on its `layout:` line. G1 is never
PASS for a dump that lists no firmware line for copy #0 or #1, as a `kobs-ng` run cut short leaves it (it prints those two lines last):
without them the copies' extents can't be checked (Addendum 58's ninth review). It also refuses (UNKNOWN) some forms of `kobs_dump.txt` one
`kobs-ng dump -v` run never prints, among them a structure copy's Valid line or a firmware line listed twice, a Valid or firmware line for a
copy but 0 and 1, a copy number with a decimal digit other than 0-9, and a structure copy both found and not found (not every such form:
Sander left the others on record on 2026-11-13, FINDINGS Addendum 58 §18). On that unit copy #1 is not the stock 6.10 file but, almost
certainly, the factory's, and G1 checks a copy with the zero key only: if that image has no zero-key slot, G1 says FAIL even if the ROM
could boot it with the chip's key. Send the report either way; what then is decided when it shows (FINDINGS Addendum 58 §18). (The first
unit's has such a slot: G1 passed, FINDINGS Addendum 59 §7.)

For a report from the new instrumentation image the checker also prints, right before the gate and outside it, a section "clocks and kernel
settings (information only: no gate item, never a verdict)": the CPU, AHB and EMI clocks in MHz, derived from the six CLKCTRL registers with
every input shown (or "not derived" and why), and `kparams.txt`'s settings as the unit wrote them, with whether high-resolution timers are
active. It decides nothing; it gives the clock the CPU budgets can be checked against (they assume 360 MHz: `player/bench/armcount.sh`). A
report without them, as the first unit's first, on the withdrawn v2 (`ee97e38a…`), gets one line saying so (FINDINGS Addendum 58 §18); the
second report has them: 454.74 MHz (FINDINGS Addendum 59 §7).

## 5. The add-on image (`mdj_addon.gci`): the player and the LAN shell, opt-in per stick
**Only after §4's gate** (`docs/RELEASES.md` lists `mdj_addon.gci` as CLEARED; check its sha256 on the PC first:
`f96eb97de93d5e0a8eac2865d7745af6474056c138dd75c5fd5e8ea9f045095d`, 11,672,096 bytes: release A65 (Addendum 110); every earlier build is
withdrawn, don't flash one: `docs/RELEASES.md`). Flash it exactly like v2 (§0, §2: rename the copy on the stick). What it is (Addendum 50,
SAFETY E3): the stock image with one block appended to `rc.local` and our files baked under new names. **The stock keep-alive and the stock
app are untouched, so with no marker on a stick the unit is a stock unit** — the report logger of v2 runs alongside, as before.

Markers in the root of an inserted stick decide, at every power-on, what else happens:
| marker | effect |
|---|---|
| none, or `MDJ_STOCK` | a stock unit (the read-only report runs if the stick has `MDJ_DEBUG`) |
| `MDJ_NET` (a file whose **first line is a token** of your choice) | the LAN debug daemon starts beside the running stock app: `mdj_net.py --token TOKEN find / shell / log / get / put / deploy / shot / diag`, or `telnet BOX 7000` and type `AUTH TOKEN`. An **empty** `MDJ_NET` file starts the daemon fail-closed (beacon + log only, no shell) |
| `MDJ_PLAYER` (an empty file or a folder named exactly that, any case) | our player instead of the stock app: the checker stops the stock keep-alive and runs the player with its watchdog, give-up chain and the three ways back below. `MDJ_STOCK` on any stick overrides it |

**The one rule for every stage: if anything is wrong, pull the stick AND power-cycle.** With no `MDJ_PLAYER` the next boot is a stock unit,
whatever state the add-on got into (SAFETY E3). With the stick left in, a wedge repeats. A player that hangs before its first heartbeat
holds the panel until you do exactly this; that is the documented recovery, not a brick. Then:
1. **First boot: no marker.** Expect a normal stock unit. (Keep the report stick in if you like: `MDJ_DEBUG/2/` gets a fresh report,
   `report.txt` now from the add-on's checker log too. With the Addendum 58 add-on that report copies the whole 100 MiB boot partition, as
   §3's does (Sander's decision, 2026-11-08), on every boot with the stick in while it has 256 MiB free, so §3's rule holds while it runs:
   hands off for 10 minutes. FINDINGS Addendum 58 §18.) If the stock app then cannot write to that stick, or no new report appears, the
   add-on's read-only look raced the stock app's mount and left the stick read-only for that session (Addendum 57): power-cycle (the stick
   may stay in: nothing was written).
2. **Second: `MDJ_NET` with a token**, an ASIX AX88772 USB-Ethernet dongle on a powered hub in the front port next to the stick (the MDJ-500
   route; the LINK port on an MDJ-900), a cable to your home network. `mdj_net.py --token TOKEN find` prints the box's address within ~30 s
   of boot (DHCP, else link-local). You now have a root shell beside the running stock app, without opening the case: `mdj_net.py --token
   TOKEN shell BOX`. SAFETY E2 lists what never to type there. Remove `MDJ_NET` when done: it is a root shell on your LAN. **Only on a
   network you trust** (Addendum 57): in this stage the stock app shares the stick's root over NFS with every host on the network, so anyone
   there can read the token in `MDJ_NET`.
3. **Third: `MDJ_PLAYER`**: on a *copy* of your rekordbox stick (the player writes cues and settings back), with an empty `MDJ_READONLY` in
   its root to begin with: then it writes nothing back, until the buttons do what their labels say (§6a step 3a says when it comes off); the
   dongle still in if you want the log live (`mdj_net.py --token TOKEN log BOX`). Put an empty `MDJ_STOCK` file on the stick you reflash
   stock from, so that stick always boots stock, and never give it the opt-in marker. A stick that is slow to show up at power-on gives a
   stock boot: safe, insert it again and power-cycle. Work on the copy only, never on your original stick.

**What the buttons, the screen and the settings do for a DJ is in the manual, [MANUAL.md](MANUAL.md).** Here is what whoever brings a unit up
needs beside it.

How the player behaves once `MDJ_PLAYER` has opted it in (the same checker, player and tools a boot-owning player image would carry; kernel
and stock app untouched; reflashing stock undoes everything):
- **Development loop without reflashing:** put a newer `mdj_player.armv5` on the stick as `MDJ/mdj_player` — the checker copies it to RAM
  and runs it instead of the baked one. `MDJ_KEYMAP.txt` in the stick root overrides the button table: `NAME=Bbank:centre[:window]` since
  Addendum 58 (the driver sends ladder codes, not bits: Addendum 57); a line in the old `NAME=word:bit` form is ignored, and the log says
  how many, and every other line it cannot use is logged with its line number (§6a step 3a).
- **Debugging over the LAN (Addenda 39, 50) — the fast loop:** `MDJ_NET` with a token on its first line (above). `mdj_netd` brings up any
  Ethernet interface (`udhcpc`, then `zcip` link-local if no DHCP) and serves a root shell, a live log stream (`mdj_net.py --token T log
  BOX` — checker + player + kernel), file get/put (put only under `/tmp`), framebuffer screenshots (`mdj_net.py --token T shot BOX s.png`)
  and `dmesg`. Find the box with `mdj_net.py find` (UDP beacon, no token needed). **Hot-deploy without reflashing or even pulling the
  stick:** `tools/mdj_net.py --token T deploy BOX mdj_player.armv5` (cross-built as in `verify.sh` §2) pushes the binary to RAM and restarts
  the player onto it; a push that crashes 3× early is dropped back to the baked player automatically. Hardware: the LINK port (MDJ-900) or a
  **cheap ASIX AX88772 USB-Ethernet dongle** on a powered hub in the front port next to the stick (the MDJ-500 route — that driver is
  already in the kernel). Use it on a home network for bring-up, remove `MDJ_NET` when done.
- **Getting back to the stock firmware** (Addendum 42) — the stock app is where SHIFT+USB → Update lives, so reaching it is all a reflash
  needs; for the reflash itself, pull the stick and power on again with only the flashing stick in (§0). In the order you would try them:
  1. **Hold SHIFT + EJECT for 3 seconds, then let go** while the player runs. After 1 s the screen says "KEEP HOLDING: STOCK FIRMWARE", at 3
     s "RELEASE: STOCK FIRMWARE"; when you let go the player saves, unmounts the stick and the stock app starts. It waits for the release on
     purpose: EJECT held for about 4 s is the driver's own "long EJECT", which makes the stock supervisor kill the stock app — so the stock
     app must not start while you are still holding it. (A jammed button: it hands over at 10 s anyway.) This reads the driver's own
     EJECT/SHIFT lines, so it works even when the rest of the button map is still wrong on the first boot — **provided the panel's EJECT
     button is wired to the line the driver reads** (GPIO 21; SHIFT is GPIO 49). The panels have both buttons (VirtualDJ's hardware manuals
     list EJECT and SHIFT for the MDJ-600 — described there as the MDJ-500's layout with a CD button in place of SETTINGS — and for the
     MDJ-1000), and the driver sets those lines up on every unit type. On the first MDJ-900 both were seen, each as a signal of its own
     (2026-11-15, FINDINGS Addendum 60 §4). This way back is tested on a computer, and has not been tried on a unit yet. On another model
     look at the two lines first, with `MDJ_DIAG` (below): `MDJ/diag/0/input.txt` must show `eject=` and `shift=` change while you press
     each. Until then, pull the stick and power-cycle.
  2. **Put a file or folder named `MDJ_STOCK` in the root of a USB stick** (FAT32 or NTFS — not exFAT, which this kernel cannot read). Any
     case, any extension: `MDJ_STOCK`, `mdj_stock.txt` (what Notepad saves) and `MDJ_STOCK.rtf` (TextEdit) all work, on any partition of the
     stick. Either insert it while the player runs (it hands over within a second or two), or have it in the socket when you power on (the
     player then never starts). Remove the file to get the player back. This needs no button. It is tested on a computer, and has not been
     tried on a unit yet. What always works is to pull the stick and power-cycle.
  3. **Do nothing**: if the player can't drive the screen, buttons or audio it exits at once, and if it keeps crashing (3 times within 30 s,
     or 5 times within 10 minutes) or stops responding for a minute, the boot script gives up on it and starts the stock app. When that
     happens on a stick with an `MDJ` folder and no `MDJ_READONLY*` entry, the reason and the two logs (the boot script's and the player's)
     are appended to `MDJ/last_fallback.log`. Each record starts with the reason line, older records stay ahead of it, and nothing is added
     once the file holds 1 MiB (delete it to start afresh). A stick with `MDJ_READONLY*` gets nothing — but for one case, which Sander
     accepted on 2026-11-13 as the question put it to him, a multi-volume stick swapped in "at a precise moment, after the checker's first
     look": in fact such a stick swapped in at any time after the boot script's first look, whose `MDJ_READONLY*` sits on another volume,
     can get one record appended when the boot script gives up (FINDINGS Addendum 58 §1.6; whether his acceptance stands at that reach is
     open, §17 there). A second case, a stick swapped in at the very moment of the write, is a known limit too, which he accepted on
     2026-11-14; it cannot happen in practice: that moment lasts a few hundredths of a second, and a new stick takes at least a second to
     show up. Should the boot script itself ever stop in the add-on image, nothing of ours is left running: pull the stick and power-cycle
     for a stock unit (in a boot-owning player image the wrapper installed as `cdmp_next_checker.sh` would run the stock keep-alive loop
     instead). The boot script is tested under the box's own BusyBox ash with a simulated stick, crash, hang and filesystem matrix
     (`player/tests/checker_test.sh`, `player/tests/boot_soak.py`).
- **Settings** persist on the stick as `MDJ/mdj_settings.txt` (a stick with an `MDJ_READONLY*` entry in its root — any case, any extension,
  Notepad's `MDJ_READONLY.txt` too — is never written, the boot script's fallback log included since Addendum 58's seventh review but for
  the swap cases above; the file is read with a BOM, CRLF, blanks around the `=` and any case of key: Addendum 58 review F13); the stock
  settings volume is not touched. rekordbox's **My Settings** (`PIONEER/MYSETTING*.DAT`, written by rekordbox's export) are taken by
  themselves, once: the player notes in that file which ones it took (`rb_taken`), so a button pressed afterwards counts, at the next start
  too, until rekordbox has written other ones (release A64, FINDINGS Addendum 105; until then the files' dates decided, the unit has no
  clock, and My Settings came back at every start). Beside a file that notes none, made on a computer or by an older release, they are taken
  where they are newer than it. SHIFT+MENU reads them again by hand ("MY SETTINGS LOADED" on the screen), but only on a unit that has a MENU
  key, and none has one of its own: no unit type's built-in buttons include MENU, so it exists only where `MDJ_KEYMAP.txt` names a button
  for it (`MENU=Bb:c`; DECISIONS Q296). `rb_settings=0` in the file turns the automatic part off. AUTO CUE is on by default (-78 dB), so a
  loaded track parks at its first sound like a CDJ. Also honoured (Addendum 35): EJECT/LOAD LOCK (`load_lock`), play mode CONTINUE/SINGLE
  (`play_mode`), the end-of-track alert, and VINYL SPEED ADJUST: on an MDJ-900 or MDJ-1000 the STOP TIME and START TIME knobs, a vinyl-style
  stop and start on PLAY/PAUSE; on the other models `brake_ms` / `start_ms` in the file (0 = instant, 5,000 at most; a CDJ's knobs go to
  five and a half seconds), which do nothing where the knobs are.
- **Hot cues on four buttons (Addendum 51).** Every MDJ has HOT CUE 1–4. The player keeps all eight rekordbox cues (A–H, with their colours,
  written back to the stick) and the four buttons drive a **bank**: a bare tap of SHIFT — pressed and released within 600 ms with nothing
  else touched, once SHIFT has been seen released at least once — flips A–D ↔ E–H ("HOT CUES E-H" on the screen; the pad row shows the live
  four bright over a white underline, the other four dimmed; each button's LED shows the cue it drives now). SHIFT held + button still
  deletes, SHIFT+EJECT is still the hatch (anything used while SHIFT is down makes it an ordinary SHIFT, never a flip). Every new track
  begins with A–D (release A64). `hotcue_bank=0` in the settings turns the bank off: four cues, a SHIFT tap does nothing.
- **What the DJ sees and presses since release A64 (FINDINGS Addendum 105 §8; DECISIONS Q299 to Q305).** The lights of PLAY and CUE are a
  CDJ's: both lit while a track plays; standing on its cue point PLAY blinks and CUE is lit; standing anywhere else both blink, for CUE then
  sets a new cue point there. A **folder of playlists** opens with BROWSE's push, and BACK leaves it. WAVE on a track without 3-band data
  says `NO 3-BAND WAVEFORM ON THIS TRACK`. SHIFT+CUE does nothing. **TRACK SEARCH and CONTINUE pass over a track that cannot be played** (an
  AAC, a file that is missing or damaged) and say how many: `1 TRACK SKIPPED: CANNOT BE PLAYED`; where no other follows, `NO MORE TRACKS
  THAT CAN BE PLAYED`. After 50 in a row it stops, and TRACK SEARCH pressed again goes on from there. A track picked in the browser is
  refused with a message, and the deck stays as it was; but a damaged MP3 is found only as it loads, and the deck is empty then. SHIFT+LOOP
  IN, which halves a loop, stops at a CDJ's shortest one, 1/150 of a second.
- **The audio path and its knobs (Addendum 51).** The audio thread renders one period and writes it; the latency from a button to the DAC is
  the buffer: `audio_period` × `audio_periods` frames (default **256 × 4 ≈ 23 ms**; the first builds used 512 × 4 plus a 90 ms render-ahead
  ring — gone). `audio_tune=1` (default): an xrun while the outputs are live steps `audio_periods` up by one, saves it to the file and
  reopens the PCM (muted, live again after 0.3 s), at most once per 10 s and up to 8 periods — the unit converges on the smallest buffer
  that holds under its own worst case. `audio_rewind=1` (default **0** until it has run on a unit): an absolute jump — hot cue, cue, memory
  call, reloop, beat jump, search, the slip return — rewinds what is queued beyond a 1.5-period margin (`SNDRV_PCM_IOCTL_REWIND`) and
  re-renders it, so the jump is heard after the margin (≈ 9 ms at 256) instead of after the buffer. Every transport key is timed: `latency:
  HOT1 -> DAC 11.3 ms (queued 384 fr, rewound 1280 fr)` in the player log, at most once a second, and a summary line (min / avg / max,
  rewinds, xruns) at exit — the report and `mdj_net.py log` show them. A new geometry takes effect at the next player start (over the LAN:
  `mdj_net.py restart`); for one run without touching the stick, `mdj_player --audio PERIOD:PERIODS[:REWIND]` (self-tuning off, nothing
  saved).
- **Scratch and slip (Addendum 52).** The platter is read by **position tracking** by default (`scratch_model=1`): the encoder's tick count
  since the grab is the reference, a continuous estimate runs between the ticks, and the audio is pulled onto it — on a simulated 2048-tick
  platter a slow drag jitters 3.8 % instead of the old model's 14 %, and the audio never drifts from the hand (`player/tests/scratch_test.c`
  prints the table for 256..4096 ticks/rev; the real `JOG=` resolution from `mdj_input_test` picks the row). `scratch_window` (ticks
  averaged for the velocity, 16) and `scratch_corr_ms` (the pull's time constant, 20) are the two knobs; `scratch_model=0` is the velocity
  model of the first builds. Reading the source faster than 1.25x (scratches, backspins) now goes through anti-aliasing sinc banks, so a
  backspin folds less of the top octave into the mids. **SLIP PAUSE** (VINYL mode): with SLIP on, PLAY/PAUSE stops the sound (with the vinyl
  brake if set) while the track runs on silently — the SLIP LED blinks, SLIP shows red — and PLAY lands where the track would have been, or
  goes on in the loop if one runs. The platter meanwhile plays and goes back to the silence; a hot cue, let go, goes on with the track. In
  CDJ mode PAUSE ends the slip.
- **BEAT SYNC over Pro DJ Link, LINK, KEY SHIFT, active loops (Addenda 53, 55, 96, 98, 99).** The player joins **Pro DJ Link** — the network
  of Pioneer DJ / AlphaTheta players, mixers and rekordbox — on the LINK port as a player: it brings the port up and, when nothing else gave
  it an address within 3 s, takes a 169.254.x.y one from its MAC (runtime state only — a power-cycle forgets it; with `MDJ_NET` the LAN
  daemon's DHCP lease wins), then claims a **player number** the way a CDJ does: `player_number=` in the settings (1–4), or the lowest free
  one (0, the default, a CDJ's AUTO). The number shows in a box beside the BPM (red while a DJM says our channel is on air). CDJs, a DJM and
  other MDJs then share one tempo master (UDP 50000–50002; another MDJ also sends a beacon once a second on 7010 with its key and whether it
  shares its stick). **SYNC** (the MDJ-900's SHIFT+SEARCH back) follows the master, since release A65 as a CDJ-2000NXS2 does (DECISIONS
  Q309, Q311, Q312; FINDINGS Addendum 107): the tempo at once, to just under +100 % whatever the fader's range (from there on the deck stands at the
  bound, and the screen's SYNC blinks red), and the beat at once too: a deck that plays skips to the nearest beat, half a beat at most, and
  does so again when a hand lets go of it or a loop off the beat is left. **PLAY on a synced deck starts on the beat**, from anywhere in the
  track and never from before its place, and so does a hot cue on a paused deck: it waits for the beat in silence, half a beat at most, or
  starts that much further on. A nudge, a pitch bend or, while the deck plays, a hot cue off the beat (QUANTIZE off) is the DJ's own timing:
  the deck keeps the tempo and lets the beat be (`BPM SYNC`) until SYNC is pressed again. A track that rekordbox has not analysed plays at
  the fader's tempo, the word SYNC grey. With nobody master, SYNC asks the player it hears to become master. **MASTER** (SHIFT+SYNC; the MDJ-900's SHIFT+SEARCH forward) asks the current
  master to hand over (as a CDJ's MASTER button does); when the master's track ends or it stops while a synced deck plays, it hands master
  to that deck — at the tempo it was matching, not where its fader stands; a master silent for 8 s is replaced. SYNC is a switch of its own,
  as on a CDJ: it stays on while the deck is master and is followed again once master moves on (the MDJ-900 has no light for either: the
  screen says SYNC or MASTER); a deck whose SYNC is off keeps playing at its tempo when master leaves it. A DJM's touch screen (sync on/off,
  master) works on our deck too. `prolink=0` keeps the player off Pro DJ Link altogether. The tempo fader is parked while synced (and after
  such a handover) and takes over again once moved through that value. **LINK** (release A63: Addenda 96, 98, 99): the panel's SOURCE SELECT
  **USB** and **LINK** buttons pick whose stick the browser shows, your own or the other MDJ's (a CDJ's media would need its own protocols,
  dbserver and NFS: a later step). The source stays until the other button is pressed. Their lights are solid: the source you picked is lit,
  also while your stick has no rekordbox library or none is in, and so is the source of the track that is loaded. Each source opens on TRACK
  and PLAYLIST; **BACK** goes one level up, at the top it shows the source's info, and from there it goes to the deck screen; **held for a
  second it goes to the deck screen** at once, where BACK returns to the browser as you left it. The other player's library loads in the
  background (an export.pdb over 8 MB — some 5000 tracks — is refused with `LINK: LIBRARY TOO BIG`); its tracks stream over TCP 7011,
  read-only (cues set on them are not written back). A few seconds of silence on the cable leave the browser as it is, but after 3 s of it a
  track picked from that player is refused until it is heard again (`LINK: PLAYER SILENT, NOT LOADED`); `LINK LOST` shows when the other
  player has been silent for 10 s and does not answer, and the source stays LINK until you press USB. A track whose other player goes away
  while it loads is not loaded (`LINK: READ FAILED, NOT LOADED`): the deck is empty then, and the message shows on whatever screen you are
  on, the browser's in its top bar. For a WAV, AIFF or FLAC the player first reads the file's sample rate, with your track still in place;
  if the other player does not answer that, your track stays. An AAC, a sample rate above 192 kHz, or a file of your own stick that is
  missing or damaged, picked while another track loads, is refused at once and the load goes on (a damaged MP3 is found only as it loads,
  and so is a missing one on the other player's stick: the deck is then empty, with a message); a WAV, AIFF or FLAC on the other player's
  stick takes the load's place before its rate is known. On a unit without these two buttons name them in `MDJ_KEYMAP.txt` (`USB=Bb:c`,
  `LINK=Bb:c`); MENU, where a unit has it, steps within the source. The line `MENU=B1:2336` that release A62 needed on the MDJ-900 is no
  longer applied there and can go, and so can the small export on a stick that only carried the keymap: the player reads the keymap from a
  stick without a library too. With that line the MDJ-900 also loses its MENU key, and SHIFT+MENU with it (My Settings by hand, above);
  `LINK=-` with the line kept brings both back, at the price of the LINK button. Only the stick's `Contents/` and `PIONEER/` are served —
  never its root, where `MDJ_NET` keeps the LAN shell's token. `link_share=0` stops serving your stick. **KEY SHIFT** ±12 semitones
  (SHIFT+LOOP SIZE −/+, or `KEY_DOWN=`/`KEY_UP=` in `MDJ_KEYMAP.txt`; the MDJ-900 has no LOOP SIZE), **KEY SYNC** (SHIFT+MASTER TEMPO, or
  `KEY_SYNC=`; on the MDJ-900 only so, SHIFT+KEYLOCK is its AUTO CUE) moves the key to the nearest one compatible with the master's (a
  CDJ-3000 or an MDJ sends its key; older CDJs do not); the header shows the sounding key (`Fm>Am`). rekordbox's **active loops** engage
  when the playhead reaches them; memory cues show their names, and `NEXT CUE 3.2` counts bars and beats to the next one.
- **The control driver**: the stock app loads `/modexample.ko` and creates `/dev/keyb`, `/dev/vfd`, `/dev/fbuf`, `/dev/wheel` itself
  (nothing in init does), so the checker now does the same right before starting our player (Addendum 35). If the panel is dead but the
  screen works, this is the first thing to check: `lsmod`, `ls -l /dev/keyb`, `/tmp/mdj_checker.log`.
- **First boot without a serial console** (recommended): put an empty file `MDJ_DIAG` in the root of the stick next to the rekordbox export.
  **That name is matched exactly** — `MDJ_PLAYER` counts in any case but without an extension (`MDJ_PLAYER.txt` does nothing), `MDJ_STOCK*`
  and `MDJ_READONLY*` in any case and with any extension — so a Windows box with extensions hidden will save `MDJ_DIAG.txt` and the
  diagnostics will not run, with nothing in the log and nothing on the screen (Addendum 58's eighth review, stick-5). The diagnostics also
  need that export's `PIONEER/` folder: on a stick without it the player writes nothing, leaves `MDJ_DIAG` where it is and says so on the
  screen for 5 s, then starts (its seventh review). Since its eighth review (stick-3) a stick the diagnostics cannot write — read-only,
  NTFS, full, or something else sitting where `MDJ/` should be — also says so on the screen for 5 s and keeps `MDJ_DIAG`, so you can swap to
  a stick that can be written and boot again. Then boot, and follow the screen — it names each LED as it walks the LED map (film the panel
  with a phone), then asks for every control to be touched for 40 s. Pull the stick afterwards and send `MDJ/diag/0/` (dmesg, /proc, /dev
  majors, sysfs, `report.txt`, `input.txt`): the keymap, LED map, fader range, jog ticks, the ALSA cards, panel geometry and the driver's
  majors all come out of that one folder. The flag is renamed into the folder, so it runs once per request. (Addendum 35)
- **Formats**: MP3, WAV, AIFF (incl. AIFF-C), FLAC (16/24-bit, any rate; a 48 kHz file plays through the resampler at the right speed). AAC
  `.m4a` is refused with a toast. FLAC files from ffmpeg have no seek table: the player's own probe seeks cost 1 to 3 reads of 16 KB each,
  so a far jump on FLAC may cost two periods of silence (23 ms) instead of one (Addendum 36). A damaged FLAC plays what is left of it, with
  silence where something is missing (release A64); when more than two seconds are gone from its middle and its end is gone too, it can stay
  silent from the first place on. A WAV or AIFF may have up to 8 channels; the first two are heard.
- **What does not fit, the player says** (release A64, FINDINGS Addendum 102). It holds 4,096 tracks of a stick, 256 playlists, 16,384
  entries of them (2,048 of one), 2,048 artists and as many albums. A library with more says so as the stick goes in (`LIBRARY: ONLY 4096 OF
  5000 TRACKS`), and the list's top right corner and the info show how many there are (`1/4096 OF 5000`). `LIBRARY FILE DAMAGED: PARTS
  MISSING` means that the export breaks off, `NO TRACK LEFT` that nothing of it can be read: export the stick again. A track of more than
  five hours plays without its waveform (`ANALYSIS TOO BIG: NO WAVEFORM`), and one of more than about 3 hours 30 minutes shows the RGB
  waveform where others show the 3-band one; beside two libraries of 4,096 tracks that begins at about 2 hours 15 minutes. `LINK: NO MEMORY
  FOR ITS LIBRARY`: load a shorter track, or one with fewer hot cues, then press LINK again. `NO SOUND: OUTPUT FAILED, TRYING AGAIN`: the
  sound hardware gave an error; the player tries again every second and says `SOUND IS BACK` when it works.
- **USB pulled while playing**: the deck plays on from its buffer (up to 40 s) and pauses itself when that runs out, NO USB blinks on the
  screen; put the stick back and press PLAY — it resumes at the same frame; if it came back within the buffered time nothing was audible.
  Settings and cue write-backs wait for the stick. (Addendum 35)
- First run checklist on the unit. **The control driver allows ONE open of each of its devices** (a second open of `/dev/keyb` or `/dev/vfd`
  gets "Device or resource busy" — Addendum 42), so the bring-up tools can only run while no player (and no stock app) holds them: on the
  serial console or the `mdj_net.py` shell, `: > /tmp/mdj_hold; killall mdj_player` (the unit's BusyBox has no `touch`, nor `head`, `sed`,
  `cut` or `basename`: SAFETY B1; the boot script then waits instead of restarting it; a test player pushed with `mdj_net.py deploy` runs as
  `mdj_player.override`, which `killall mdj_player` does not match: stop it with `kill $(pidof mdj_player.override)`, FINDINGS Addendum 61),
  run the tools, `rm /tmp/mdj_hold` and the player comes back within a second. `MDJ_DIAG` needs none of this — it runs inside the player.
  `mdj_input_test /dev/keyb -t 60` (a line when a ladder button goes down, `ladder: bank B adc A down (HOT1)` or `(not mapped: NAME=BB:A in
  MDJ_KEYMAP.txt)`, one at its release with the lowest and highest reading, `ladder: bank B released (adc LO..HI while down)`, and the
  decoded record with its raw 43 bytes only when the record changes or carries a jog or browse delta — Addenda 57, 58; the labels are the
  MDJ-900's defaults, `-u 0x15` gives the MDJ-500's), `mdj_output_test` (LED map, then the unit type and a walk of the jog center display:
  on an MDJ-900 note which ring segment lights at 12 o'clock and the direction — `--jog-only` skips the LED walk; the MDJ-500 reports "no
  jog center display", which is correct), confirm the 480x272 framebuffer, read `/tmp/mdj_checker.log`. The player logs `unit type 0x.. ->
  jog display: ...`, `audio: card N (...)` and, 0.7 s later, `audio: outputs live` at start.
- **Audio power-up (Addendum 38)** is the stock app's sequence, read from its code and the driver's: ext-mute on → DAC card opened (card 1
  like the stock app, or the card named adc/dac in `/proc/asound/cards`; the other card is mirrored for the digital out) → the DAC-error fix
  ioctl → 371 ms of the stock "settle" signal (full-scale plateau, ramp to zero; the ext-mute still holds the outputs) with the headphone
  amp powered up 180 ms in → silence → ext-mute off after 0.3 s of clean output. On an xrun the outputs are muted for 0.3 s (stock does the
  same). If the box is silent: `cat /proc/asound/cards` (two cards expected: "mxs adc/dac" and "mxs spdif"), `ls -l /dev/snd` (the player
  and the checker make missing nodes from sysfs), `--pcm /dev/snd/pcmC0D0p` to force the other card, and the player's `audio:` log lines.
  The ioctl numbers themselves are no longer a guess (`ledproto_test` pins them to the driver's dispatch).
- **CPU check** (Addenda 29 and 54 predict ~15 % of the core at one instruction per cycle while playing an MP3 with the screen on, ~25 %
  with master tempo, ~32 % with master tempo and a key shift of −12 while browsing, ~42 % for the same on a 24-bit/192 kHz FLAC; FLAC costs
  a third of an MP3 at CD quality, WAV/AIFF almost nothing; the real figure will be higher because of memory stalls — Addendum 54 §1 has the
  table): with a track playing, `top -d 2` on the serial console (the audio thread shows as `RT` priority), `cat /proc/loadavg`, and `cat
  /proc/asound/card0/pcm0p/sub0/status` for xruns. `cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq` says whether the kernel left
  the bootlets' 360 MHz alone. If anything stutters: `wave=0` in the settings file selects the RGB waveform (0.56 M instructions a frame vs
  0.72 M for 3-band), `interp=0` the 4-tap resampler (5 M/s instead of 14 M/s) — both are the knobs, neither should be needed by the
  numbers.
- **RAM check** (Addendum 34: the box has ~40 MiB free after the kernel and the 19.4 MiB root filesystem in RAM; Addendum 54: with every
  page locked, as the player locks them; Addendum 55: 13–14 MB playing from its own stick, ~15 MB in a LINK session, now that the library's
  tables are sized to the export): `free` and `cat /proc/meminfo` once at the prompt (expect `MemTotal` ≈ 59–60 MiB), then every `loaded …`
  line the player logs ends in `rss N kB (peak M kB), locked` — its own `/proc/self/status`. Load a track, browse, let artwork come up, LINK
  to the other unit, load again: `peak` over ~18 MB means the model in Addenda 54 and 55 is wrong somewhere. No swap on the box, so this is
  the figure that matters — `rss`, not `VmLck`: the kernel counts a locked mapping whole even where 2.6.31 has not populated it (a thread's
  stack), so `VmLck` reads high. A LINK library load adds the other player's export.pdb in `/tmp` (RAM) while it parses (~1.6 KB a track, at
  most 8 MB); a long track adds ~3 MB of waveform per hour; the library's tables take ~0.6 KB a track (410 KB for [the library's size] tracks; the pdb is
  read a page at a time).

## 6. The MDJ-500/600 specifically
Same image: Gemini ships one `cdmpnext_update_6.10.gci` for the MDJ series and the kernel, the driver and the stock app all branch on a
hardware strap at run time (the MDJ-500 is unit type 0x15, "MDJ_250" in the driver's own naming; 0x11 is the MDJ-600). The player reads the
type at start (`unit type 0x15 (MDJ_250=MDJ-500) -> 4 hot cue pads, jog display: none` in the log) and adapts: no hub display (the four hot
cue buttons and the bank are the same on every model since Addendum 51). Expect the same 480x272 panel path as the MDJ-900. No LINK port:
the LAN shell needs an AX88772 dongle on the front USB hub. Unit-specific numbers go into `MDJ_KEYMAP.txt` on the stick, no rebuild needed:
the buttons in Addendum 58's ladder format (every model sends ladder codes: Addendum 57), `PITCH=min:centre:max` for the fader (the driver
reports it as −400..+400 around a fixed, uncalibrated centre — Addendum 32; read the three values off `mdj_input_test`: fader at the bottom,
in the centre detent, at the top; expect about −400, a small number, +400), `JOG=ticks` for one platter revolution (turn it exactly once
with `mdj_input_test` running and sum the deltas: every record with a jog delta is printed, so the printed `jog=` values sum to the turn;
until it is measured the player assumes 1024 on the MDJ-900/1000 and 2048 on the MDJ-500/600). Run the tool as `mdj_input_test /dev/keyb -u
0x15` on an MDJ-500 and `-u 0x11` on an MDJ-600, so that its labels are this unit's defaults: without `-u` it labels presses with the
MDJ-900's, and bank 2 at 805, 1065 and 1315 then prints as LOOP IN, LOOP OUT and RELOOP, which the player does not map on these units, so
those buttons need their `MDJ_KEYMAP.txt` lines like any unnamed one (Addendum 58's sixth review, input-3). Order of operations is the same:
stock 6.10 first, v2 and its gate, then the add-on image (§5).

## 6a. The MDJ-900 specifically, and the first week with a pair
The 900 is unit type 0x05 ("MDJ_750_VFD": the HT1621 glass in the platter hub) or 0x0d ("MDJ_750_LED": the 36-LED ring) — the log line at
player start says which, and the jog centre display code follows it. Panel: four HOT CUE buttons (§5: the bank), LOOP IN / OUT / RELOOP,
four auto-loop buttons, SLIP, VINYL, KEYLOCK, BPM TAP, pitch bend ±, the 100 mm fader, BROWSE/BACK, EJECT, SHIFT, the mode buttons, and
three knobs that arrive in the input record as `knob[]`: START TIME and STOP TIME, which the player uses since release A59, and FILTER,
which it does not. The LINK port is a USB-attached LAN9500 (`smsc9500`; it comes up as `usb0`, renamed `eth0`) — with `MDJ_NET` on the stick
the LAN shell is reachable there with no dongle (§5).

**With two units, keep one stock.** Unit A never gets flashed until unit B has finished every stage below; it is the answer to every "is
that normal?" (screen brightness, jog feel, button travel, what the stock app shows for the same track) and the player you mix on meanwhile.
Then, on unit B, in this order and never two steps in one session:
1. "Current version" on both units, read as §1 step 1 says: power on with the stock stick alone in the unit, SHIFT + USB, the update list's
   top line. Unit A: read it, then BACK, never SELECT. Unit B: 6.10, or older and brought to 6.10 by §1 (that list's SELECT). Newer on
   either: BACK and stop.
2. §2–§4: v2, the report, the gate. The report does not capture the buttons (Addendum 57): they are resistor-ladder codes, not bits, and
   their values come from `MDJ_DIAG` or `mdj_input_test` (step 3a), as do the pitch fader's three numbers (§6).
3. §5, the add-on, stage by stage: no marker → `MDJ_NET` → `MDJ_PLAYER`. Stop at the first thing you cannot explain; pull the stick,
   power-cycle, read the log over the LAN or from `MDJ/` on the stick.
3a. **The buttons, before anything else on stage 3** (Addendum 58). An MDJ-900's are in the player, by the readings of the first unit (all
    but SETTINGS, MIDI and BPM TAP, which do nothing), and work so on both units they were tried on: no keymap is needed, unless a button
    answers to another one's name. The other models' tables are UNVERIFIED: they name only HOT1–4, VINYL, MASTER TEMPO and SLIP, on an
    MDJ-1000 also LOOP IN/OUT and RELOOP, from the stock app's tables, and PLAY and CUE not at all (HARDWARE-ABI). There, or where a button
    is wrong:
   - First put an empty `MDJ_READONLY` in the stick root: while it is there the player writes no settings and no cues to the stick, whatever
     a wrongly named button does. Any entry whose name starts `MDJ_READONLY` counts, in any case and with any extension (Notepad's
     `MDJ_READONLY.txt` too), as `MDJ_STOCK*` does. With write-back off, the first press that stores or deletes a cue after a track load
     toasts "CUES NOT SAVED: WRITE-BACK OFF" 1.5 s later, once; every such press is in the log, and a press that calls a stored cue is
     neither (Addendum 58's second review, S27 and S28). (`MDJ_DIAG` still writes its folder.) With `MDJ_READONLY` on the stick a crash-loop
     log is not kept: the boot script writes no `MDJ/last_fallback.log` there either (Addendum 58's seventh review). Take the marker off to
     get one (on the copy only), or put `MDJ_NET` on the stick as well and read the logs over the LAN.
   - Find the buttons. Write down an order first, e.g. row by row, left to right. Then, either:
     - put `MDJ_DIAG` on the rekordbox stick (that name exactly, not `MDJ_DIAG.txt`, and it needs `PIONEER/`; §5) and press every button
       once in that order when the screen asks (it records 40 s: about one a second); or
     - in the `MDJ_NET` shell, run `: > /tmp/mdj_hold; killall mdj_player` (not `touch`: the unit has none), then `mdj_input_test /dev/keyb
       -t 120`, and press them in that order. Each press prints `ladder: bank B adc A down (NAME)` or `… (not mapped: NAME=BB:A in
       MDJ_KEYMAP.txt)`, and its release `ladder: bank B released (adc LO..HI while down)`. The suggested `NAME=BB:A` is the press's first
       latched reading; it is not within any fixed distance of the settled value (49 is the driver's agreement between two consecutive
       samples before it latches, not a first-vs-settled bound: the fifth review's player5-7). Take the centre from the release line's
       LO..HI range, the end of it the settled readings sit at. A reading more than 100 counts from the first one is another button (the
       tool prints a release and a new down line: Addendum 58's second and third reviews). If a release's range spans more than 49 counts,
       press that button again, alone, and take the centre from the press whose range is narrowest; if every press of it is wide, send the
       lines. The two positions the stock app gives a 70-count window (bank 0 at 2595, bank 1 at 2845) can print one press as two: take
       those together. A button whose readings spread wider than ±39 needs a wider window (`:w`). Send the folder or the output either way.
   - Write the map into `MDJ_KEYMAP.txt`, one line per button, using the player's names (`mdj_keymap.h`: `PLAY`, `CUE`, `SYNC`, …):
     - `PLAY=B2:0` puts PLAY at bank 2, ADC 0;
     - a default that names the wrong button gets `NAME=-` (a blank, a tab or a `#` comment may follow it; it holds on every unit type,
       Addendum 58 review F6);
     - two buttons of one bank closer than 80 counts each get a window under half the distance, `NAME=Bb:c:w`: the key is down while |adc −
       c| < w.
   - `rm /tmp/mdj_hold` (or power-cycle) and the player reads the file. Its log counts any line still in the old form. Every line it cannot
     use is logged with its line number and why (`keymap: MDJ_KEYMAP.txt line N ignored (…)`), the first 20 of them, so check the log. Press
     each button again: each must do what its label says and nothing else.
   - **From release A59** (DECISIONS Q54, Q196; FINDINGS Addendum 82 §12) each mount builds them afresh: the unit's defaults (on the MDJ-900
     the first unit's measured ones), the stick's file on top. A stick without the file gets the defaults, a deleted line takes effect at
     the next mount, and PLAY and CUE never lose their button (where the defaults have none for them, they keep the last one) unless the
     file says `PLAY=-` or `CUE=-`.
   - Then the LEDs: the `MDJ_DIAG` walk (film the panel) or `mdj_output_test`. For each LED the walk shows at another bit than
     `mdj_lights.h`'s map, add `LED_NAME=bit` (`LED_PLAY=…`; SLIP is bit 21 by default, from the driver).
   - Only when buttons and LEDs are right, remove every `MDJ_READONLY*` entry (any one of them keeps write-back off). From here the player
     writes settings and cues to the stick: keep to the copy.
   - SHIFT+EJECT and `MDJ_STOCK` (§5) don't use the ladders, so they don't depend on this map.
4. **The scratch numbers, first.** With `mdj_input_test` running, turn the platter exactly once, slowly, and sum the deltas: that is `JOG=`
   for `MDJ_KEYMAP.txt` — and the row of `scratch_test`'s table that applies to this unit. Then, playing: a slow drag, a baby scratch, a
   backspin, a grab-and-hold, on the add-on player and on unit A's stock app; then the cases the review made exact in the sim (FINDINGS
   Addendum 52 §6): a scratch inside a 1-beat loop, a scratch with DIRECTION REV lit, a slip hot cue tapped under the hand, a pull back to
   the very start of a track. Each must simply follow the hand. If the slow drag warbles, raise `scratch_window` (24, 32); if a quick baby
   scratch feels late, lower it (12) or `scratch_corr_ms` (15). The settings file is the whole state.
5. **The LINK port, with a laptop as the other player** (unit A is still stock). Cable from the laptop to unit B's LINK port; the laptop
   takes a 169.254.x.y address by itself. Unit B's log says `prolink: ports 50000-50002 open; timer resolution N ns` — send that line: it
   says whether the box has high-resolution timers (1 ns) or ticks (10000000 ns at HZ=100: the beat thread then reads the clock for the last
   tick before each beat, and that costs CPU) — then `prolink: ...: announcing "MDJ-900", claiming ...` and `prolink: we are player 1`. On
   the laptop, `tools/mdj_prolink_peer.py --iface <its interface> --number 2 player --bpm 128 --master` plays a CDJ at 128 BPM;
   `tools/mdj_link_peer.py listen` shows unit B's MDJ beacon. Load a track on unit B, press SYNC (SHIFT+SEARCH back; MASTER is SHIFT+SEARCH
   forward), then PLAY: once a second the tool prints where unit B's beat packets land against its own beats, in ms by their receive time;
   they should settle within a millisecond or two. Press MASTER on unit B: the tool logs the request and its yield, and unit B is master;
   `--request-at 60` on a second run takes it back after a minute. Unit B's log line `prolink: player 1: ... beats sent N, late (> 2 ms) L,
   dropped D, latest U us; superseded unsent S, held H` (once a minute) says how well its beat thread keeps time on the box (S: beats the
   clock's estimate jumped more than 5 ms past, dropped and counted; H: beats it moved past by less, sent at their time: Addendum 58): send
   it. `mdj_link_peer.py get <unit B's address> PIONEER/rekordbox/export.pdb pdb` reads the stick over the cable and prints the throughput.
   Then KEY SHIFT −12 with MASTER TEMPO on, a FLAC playing, for five minutes: the hardest case for the CPU (the clock renders two source
   frames per output frame and the stretcher runs) — the log's xrun count says whether it fits.
6. **The latency session** (only once the player has run a whole evening without a fallback): the shipped default is 256 × 4 with
   self-tuning on, rewind off. Play with everything on for half an hour — browsing with artwork, waveform zooms, the LAN log streaming, a
   FLAC — and read the `latency:` lines and the xrun count in the log. If the buffer stepped up by itself, that is the unit's answer; leave
   it. If it held, try `audio_periods=3`, then `2`, the same way. Then `audio_rewind=1`, press hot cues over a running track and listen for
   clicks at the jump; the `rewound` figure in the log says the driver honours the rewind. Anything that clicks or xruns goes back one
   notch; the settings file on the stick is the whole state, and `MDJ_READONLY` freezes it. Unit A, still stock, is the comparison for feel.
   Since Addendum 55 the audio thread asks the driver where the DAC is (ALSA's DELAY) after every period while SYNC is on or another Pro DJ
   Link device is on the network — before, only after a key press. If xruns show up there that Addendum 54 did not have, play the same half
   hour with `prolink=0` and SYNC off, which asks as Addendum 54 did, and send both logs.
7. Only then unit A, straight to the state unit B ended in — and then the pair: a cable between the LINK ports (the two claim players 1 and
   2), SYNC on one while the other plays, MASTER moved back and forth, LINK-browse unit A's stick from unit B and play from it, unplug the
   cable mid-track (the buffered window plays out, then it holds; it resumes when the cable is back).

## 6b. With CDJs or a DJM (Addendum 55)
Pro DJ Link is checked in the sim against Deep Symmetry's hardware captures — CDJ-2000nexus players and a DJM-2000nexus: every packet our
encoder rebuilds byte for byte, the Sync-Master capture replayed — and on a network against a CDJ stand-in and, with release A64's player,
an emulated CDJ-2000NXS2 (FINDINGS Addendum 107 §4), but not yet against a real CDJ; an XDJ or a CDJ-3000 is read from the protocol analysis
alone. When one is at hand, a switch or a DJM's LINK ports and the MDJ on the same network, in this order (a newer model first, if there is
one):
0. Before you start (Addendum 57): set `player_number=` to a number no CDJ in the rig uses — AUTO takes the lowest free one and can clash
   with players set to fixed numbers. Use a switch or the DJM's LINK ports without a DHCP router: without `MDJ_NET` the player gives itself
   only a 169.254.x.y address, so CDJs that got an address from a router never hear it (DHCP is planned for a later release).
1. The CDJ's LINK/INFO screen lists the MDJ (as "MDJ-900" or "MDJ-1000") under its player number; the MDJ's box shows its number; no number
   taken twice (the MDJ set to AUTO takes the lowest free one; `player_number=` picks one).
2. SYNC on the MDJ with the CDJ as MASTER: SYNC on the MDJ's screen stops blinking once in phase; by ear over a few minutes.
3. **The offset, measured** — what the MDJ's DAC adds after its ALSA buffer, the one figure no test here can know (FINDINGS Addendum 55 §4).
   The same track on both, the MDJ synced to the CDJ, both playing; record the two outputs on the two channels of one recorder (each deck
   hard-panned on a mixer's REC or booth out, or a laptop's stereo line in). In an audio editor, the time from a kick on the CDJ's channel
   to the same kick on the MDJ's is the offset. Within ±1 ms: nothing to do. Otherwise put `sync_trim_us=` that offset in µs in
   `MDJ/mdj_settings.txt` on the stick (positive when the MDJ is heard after the CDJ), power-cycle, record again: within a millisecond now.
   Then MASTER on the MDJ (the CDJ follows our beat packets) and record once more: the same. The beat packets honour the trim too, with KEY
   SHIFT (KEY SYNC) or MASTER TEMPO on as well: each goes when its beat is heard, the trim included (Addendum 58 and its reviews), with
   these exceptions, each seen in the sim only and not fixed in Addendum 58 (FINDINGS Addendum 58 §1.7, §6): a track's last beat and a beat
   caught in the trim window by a hot cue, a beat jump or a loop pull can be lost (its second review's S9); a KEY SYNC step of 4 semitones
   in one go can drop a beat on time, counted as superseded with MASTER TEMPO on and uncounted with it off (its fifth review's player5-3);
   turning MASTER TEMPO off, or KEY SHIFT to or from 0 with MASTER TEMPO off, drops the stretcher's look-ahead, about 29 ms of audio, and a
   beat inside it is never sent (its fourth and fifth reviews); a hot cue, beat jump, memory call, CUE, reloop or search made while a beat
   is pending can send that beat twice, always with a negative trim for a jump in its window, otherwise when the beat thread had just taken
   it (its sixth review's beats-1: a known limit since its fix was reverted after the seventh); a jump back landing under 3/4 of a beat
   before the beat just sent can lose that beat's replay, and a jitter on the first pass after a jump can lose the pending beat (both older,
   found by the seventh review); and a loop exit just after the loop's wrap was queued can send the beat after the loop's end in place of
   the wrapped one, and that one again when it plays, or lose the wrapped beat uncounted (its sixth review's beats-2). A negative trim (the
   MDJ heard first) is applied too, but the beat rule then does not hold beats against the estimate's jitter, so they can go a few ms early
   (FINDINGS Addendum 58 §1.7, its second review's S9 and S10). If you measure a negative offset, send it before setting it. Send the
   figures and the log's `audio:` line.
4. MASTER on the MDJ while the CDJ is master: the CDJ's MASTER light goes out, the MDJ's screen says MASTER; SYNC on the CDJ follows the
   MDJ. MASTER on the CDJ takes it back.
5. Stop the master while the other plays synced: master moves to the playing deck (the handover).
6. With a DJM: its channel faders light the MDJ's number box red on air; its touch screen's sync and master buttons act on the MDJ.
7. The MDJ's USB never appears in a CDJ's LINK menu: it offers nothing to browse (no dbserver, no NFS yet). A CDJ or rekordbox may ask for
   the metadata of the MDJ's track and get nothing: the MDJ's track info stays blank there.
8. Loops on the MDJ as master (a 2-beat, a 1-beat and a half-beat auto loop): the CDJ synced to it stays on the beat.
9. A stick the player has written (Addendum 57): put a *copy* stick on which the MDJ saved memory cues, hot cues and a loop into the CDJ,
   load those tracks and check the cues appear as set. Do not import it into rekordbox until that checks out: no real CDJ has read a
   player-written file yet, and rekordbox has read hot cues only, once (Addendum 110 §5). Anything odd: `prolink=0` in the settings takes the
   MDJ off the network, and the log's `prolink:` and `sync:` lines are what to send.

## If something ever goes wrong
- **The add-on image, any trouble at all: pull the stick and power-cycle.** Without `MDJ_PLAYER` the unit boots stock (the stock keep-alive
  is baked unchanged); then reflash **stock** via SHIFT+USB → Update if you want it gone, with only the flashing stick in the unit (§0).
- The player misbehaves but the unit boots: use one of the three ways back above, then pull the stick, power-cycle and reflash **stock** via
  SHIFT+USB → Update with only the flashing stick in the unit (§0).
- Nothing works from the front panel or a stick: the stock init still starts a root shell on the serial console (inside the case, a 3.3 V
  UART), from which `/usr/bin/cdmp_next` (and its updater) can be started by hand.
- The unit doesn't boot at all: the last resort is **i.MX23 USB recovery** (`sb_loader`/`mxsldr` over the USB-B port), which may need the
  ROM's recovery mode (a boot strap/button inside the case). Every image is checked before it leaves the PC for exactly this layer
  (`docs/SAFETY.md` A1–A6): `firmware/imgverify` runs Rockbox's independent SB tools (what the ROM checks) and the 2.6.31 kernel's own
  initramfs unpacker over it, `firmware/kobs_imgverify.sh` the unit's own updater, and `firmware/sbv2_pack.py --check` the boot-ROM rules
  (Addendum 42 fixed a command-checksum bug that would have made the ROM refuse our images).

## Files
- `mdj_instrument_v2.gci` — the flashable instrumentation image (stock + the report logger + the pre-flight: `mdj_probe`, the checker's dry
  run, `sh -n` of the checker and its wrapper on the box's own shell). Its hash is in `docs/RELEASES.md`; `firmware/build_instrument_fw.py`
  rebuilds it and `verify.sh` §3 checks the result is byte-identical. The logger is `firmware/instrument/mdj_logger.sh`, its tests
  `firmware/instrument/`.
- `mdj_addon.gci` — the add-on image (§5): stock + the rc.local dispatcher (`firmware/addon/mdj_addon.sh`) + the checker, the read-only
  report, the player and the bring-up tools under new names. `firmware/build_addon_fw.py` rebuilds it, `verify.sh` §3 checks the result is
  byte-identical; its rules and tests are in `firmware/addon/`.
- `tools/mdj_report_check.py` — reads a report folder and prints the gate (§3, §4).
- `firmware/build_player_fw.py` — a boot-owning player image, test builds only (not planned: the add-on is H).
- Before flashing ANY image, a release run of `verify.sh` passes with 0 failures (SAFETY G1; for an image with the player, a run with
  `MDJ_CLEAR=player`); §3 of it runs these, listed so you can repeat one on a single file (that never replaces the full run): `python3
  firmware/sbv2_pack.py STOCK.gci --check IMAGE` (the boot ROM's rules), `bash firmware/imgverify/imgverify.sh STOCK.gci IMAGE` (Rockbox's
  SB tools + the 2.6.31 kernel's own unpacker), `bash firmware/kobs_imgverify.sh STOCKROOT IMAGE` (the unit's own updater; STOCKROOT from
  `firmware/extract_rootfs.sh`), and `python3 firmware/gci_members.py IMAGE --changed-vs STOCK.gci MEMBERS…` (exactly which files differ
  from stock: the last member of each path is what the box runs).

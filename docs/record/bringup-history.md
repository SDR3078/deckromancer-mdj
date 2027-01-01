# How the bring-up steps came about

The part of `docs/BRINGUP.md` that told what happened on the first units, and what an older image or release did. It stood between the steps
until release A65 and was moved here word for word, in the same order and under the same headings. A line that begins with "> …" repeats the
words that stood before a piece, and still stand in `docs/BRINGUP.md`; a sentence that was made shorter there stands here whole. Nothing here
is a step: what to do is in `docs/BRINGUP.md`.

## The head: where the first units were

> **This is how it began, step by step. The add-on today is release A64: §5.**
>
> **Where we were in November 2026 (Addendum 58, released):** the image for a unit's report is the new instrumentation **v2**
> (`mdj_instrument_v2.gci`, sha256 `e4af1e2f3e9c4b9ff776ab44ee603316a81d496a2d30f41a01d777d81f9b4aaa`, Addendum 58's build under v2's name;
> `ee97e38a…`, on the first unit 2026-11-07 to 11-15, is withdrawn — don't flash it again). It reports what only the unit can tell — above
> all whether a working second firmware copy exists — and backs both copies and the whole boot partition up onto the stick (where its guards
> allow: the first unit's report on the old build did neither, below). Then the gate (`docs/SAFETY.md` §4), then the **add-on image**
> (`mdj_addon.gci`, §5, Addendum 58's build): stock keeps the boot, our player and the LAN shell are opt-in per stick, and pulling the stick +
> a power-cycle is always the way back — so the serial header (F) is no longer needed first. `verify.sh` rebuilds both images byte for byte
> from this tree (release run #16). Use the docs of this tree only, not the BRINGUP inside the older `mdj_instrument_v2_bundle.zip`, which
> predates all this.
>
> **Addendum 58 (released): §1–§4 go ahead, then §5 with all three stages once the gate passes.** Addendum 57's independent reverse
> engineering of the stock firmware found no path to a brick in v2 or in the add-on's stages 1 and 2 except by hand — an update with a
> player stick in (§0), or the stage-2 LAN shell on an untrusted network (§5) — but the Addendum 55 player misread the MDJ-900's buttons,
> its panel could freeze or go dark after the takeover, and it lost playlist entries, so stage 3 (`MDJ_PLAYER`) waited for the fix release.
> Addendum 58 is that release, with a new v2: nine independent reviews, a narrow one and a tiny one (FINDINGS Addendum 58 §19), and release
> run #16 with 0 failures and 0 skips; both images are CLEARED in `docs/RELEASES.md`. The player's button table, LEDs and jog stay
> unverified until the unit confirms them (§6a), and stage 3 starts on a copy of the stick with `MDJ_READONLY` in its root (§5, §6a step
> 3a).
>
> **The first unit (2026-11-07): §1–§3 done, the gate failed (§4).** Sander's MDJ-900 went from stock 6.6 to stock 6.10 (§1), then to v2
> (§2), and took its report (§3). The boot bits, G2 (recovery is not fused off) and G3 (no bad block) passed; G1 and G5 did not, on the
> instrumentation's own assumptions, not on anything known to be wrong with the unit (FINDINGS Addendum 58 §18): its boot partition is 100
> MiB, not 50, so v2 did not copy it; the stock app left 18.1 MiB free where the copy extracts want 20, so both were skipped, as designed;
> copy #1 sits at kobs-ng's place for a 40 MiB boot area (almost certainly the factory's), so the copies' "available" sizes differ; and the
> probe stopped in its thread test (why is a model, not yet measured: each yielding wait would cost a 10 ms tick on this kernel; the new
> probe no longer yields, and the next report reads the scheduler settings the model rests on). Sander decided the changes, now in the tree
> (2026-11-07 and 08): the logger copies the whole 100 MiB and stamps its reports with Addendum 58, the gate's G1 accepts exactly this
> unit's factory layout of the two copies, and the probe's thread test sleeps instead of yielding and reports a torn buffer at once; the
> probe's malloc line also really allocates now, as Addendum 44 planned. On 2026-11-12 he added that the report also reads the CPU clock and
> the kernel's write-back and scheduler settings (§3), and kept the image's name, `mdj_instrument_v2.gci`. On 2026-11-13 he set the probe's
> ring to 500 rounds and had the probe link the player's own atomic helpers (§3a), dropped the `cpuinfo_cur_freq` read, and held G1's
> factory layout to that unit's 100 MiB boot partition (§4); later that day he had the probe's `sched_fifo` line say what it knows, a `WARN`
> that is expected on the unit (§3a), and at the ninth review's triage he dropped the `dirty_writeback_centisecs` read (§3) and had the
> probe's thread test run the player's own acquire/release helpers, its line giving the ring's time (§3a). They are in the new
> instrumentation image, Addendum 58's v2 (`e4af1e2f…`, CLEARED in `docs/RELEASES.md`): it goes on at §2's step, and then §3 and §4 again.
> Until a report passes the gate, nothing past §4 goes on the unit.
>
> **The second report (2026-11-15), on the new v2: the gate passes**, every item (FINDINGS Addendum 59 §7). The unit boots copy #0, the
> image just flashed (`e4af1e2f…`); the probe ran every check (the expected `sched_fifo` WARN), its thread test in under a second; the CPU
> runs at 455 MHz. §5's add-on stages are next on this unit.
>
> **The add-on's stages 1–3 (2026-11-15), on the first unit** (FINDINGS Addendum 60): stage 1 behaves like stock; stage 2's LAN daemon
> answers, at a new address each boot (`mdj_net.py find`); at stage 3 the player takes over, reads the library and plays, and every ladder
> button is measured (HARDWARE-ABI). Its screen shows upside down and flickers, and beyond its stock-derived defaults only five buttons are
> named, in `MDJ_KEYMAP.txt`: the next add-on release is planned for both (HANDOVER §9 item 6). The jog, the pitch fader and the LED walk
> (§6a) are still to do.

## 3. Capture the report

### 3a. The player pre-flight is part of the report (Addendum 40)

> … thread not real-time (xruns possible under load). G5 accepts either.

v2's probe gives the first as `set accepted, getscheduler=-1 — inconclusive here (qemu doesn't emulate policy readback)…`: the same answer,
put on qemu by mistake (the first unit's v2 probe stopped before that line).

In the new instrumentation image its `malloc_2mb` line allocates 2 MiB and touches every page, so a FAIL there means the allocation failed
or its pages did not read back; v2's `malloc_12mb` line says OK without allocating (Addendum 44 §1).

v2's `ring_barrier` line runs an empty barrier in its handshake (that probe links `atomics.c`, Addendum 55).

> … not measured on a unit; the line is that measurement).

The first unit's v2 probe never got that far: it stopped in `ring_barrier`, whose waits then yielded the CPU, and its watchdog ended it
after 30 s (why, by a model not yet measured on the unit: FINDINGS Addendum 58 §18).

In that image `DONE.txt`'s first line is "mdj_instrument v2 (FINDINGS Addendum 58)", and `report.txt`'s first line carries it after the
uptime; v2's say Addendum 44.

## 5. The add-on image (`mdj_addon.gci`): the player and the LAN shell, opt-in per stick

**Only after §4's gate** (`docs/RELEASES.md` lists `mdj_addon.gci` as CLEARED; check its sha256 on the PC first:
`5ae3dca4e454b385a6eee7b4eba77eb2cfd051db7d94ba5abcb3d11a6ed20d84`, 11,672,096 bytes: release A64 (Addendum 106); A63's build `1260ed07…`,
A62's `5dd35a73…`, A61's `f66d3ff7…`, A60's `f2bc15bc…`, A59's `322ef441…`, the Addendum 58 build `e2240516…` and the Addendum 55 build
`5daa8c9b…` are withdrawn, don't flash them).

3. **Third: `MDJ_PLAYER`** (the Addendum 55 build's stage 3 waited for this release since Addendum 57: its buttons were misread and its
   panel could freeze or go dark): on a *copy* of your rekordbox stick (the player writes cues and settings back), the dongle still in if
   you want the log live (`mdj_net.py --token TOKEN log BOX`).

**Three known limits of this release**, whose fixes Sander put in the next add-on release (2026-11-13; player-1 again on 2026-11-14), and on
2026-11-30 in A59 (DECISIONS Q196): fixed from that release on (FINDINGS Addendum 82 §10-§11). None can brick the unit or write anything
outside the stick (FINDINGS Addendum 58 §1.2 and §6, SAFETY D3 and D5):
- **A rare audio dropout, usually one to two seconds** (1.1–2.2 s on a model; it can be longer, SAFETY D5): if the player loads a track or
  opens a playlist (and at a few rarer moments) just as another of its threads is reserving memory, the audio waits for it (player-1). It
  recovers by itself. Note the time and send the log. What should follow, by how the player handles a dropout (FINDINGS Addendum 51; not
  measured with this limit): a 0.3 s mute while the sound comes back and, with self-tuning on (the default), the buffer stepping up one
  notch by itself (§6a step 6 says what to do then).
- **Once `MDJ_READONLY` is off** (§6a step 3a): on a stick the kernel has set read-only after finding an error in its FAT, the player's
  settings and cue retries make it writable again and write to it (stick-1); and a settings change can count as saved though the stick never
  confirmed it (the sync of the `MDJ` folder or of the new file failed), so it may be gone at the next mount (stick-2).

## 6a. The MDJ-900 specifically, and the first week with a pair

> … (step 3a), as do the pitch fader's three numbers (§6).

Stage 3 needs the Addendum 58 add-on, the first that reads the ladders; with an older one, step 3 stops after `MDJ_NET`.

> … script writes no `MDJ/last_fallback.log` there either (Addendum 58's seventh review).

Take the marker off to get one (on the copy only: with the marker off, this release's two stick limits apply, §5 stage 3), or put `MDJ_NET`
on the stick as well and read the logs over the LAN.

- **Up to release A58, the map, `PITCH=`, `JOG=` and the LED overrides stay in RAM once read, and no mount resets them** (Addendum 58's
  eighth review, critic-2: resetting them to the bare defaults at every mount would leave PLAY and CUE unmapped on a stick without the
  file). So a stick swapped in while the player runs is read with the previous stick's calibration, and a line **deleted** on a PC takes
  effect only after a restart. While you are calibrating, power-cycle (or `: > /tmp/mdj_hold; killall mdj_player`) after each edit rather
  than swapping sticks, and keep the file on every stick you use on this unit.

From here the player writes settings and cues to the stick, with this release's two stick limits (§5 stage 3): keep to the copy.

> … the `latency:` lines and the xrun count in the log.

If the buffer stepped up by itself, that is the unit's answer; leave it — unless it stepped up right after a dropout of a second or more,
A58's known limit (§5 stage 3, player-1; fixed from release A59): then note the time, send the log, and if `MDJ/mdj_settings.txt` shows the
step, put `audio_periods` back one notch (the step was most likely the dropout's: the self-tuning steps up after a dropout while the sound
is live, FINDINGS Addendum 51; if the unit needs it, it steps up again).

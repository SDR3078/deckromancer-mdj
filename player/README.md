# MDJ replacement player

A from-scratch player for the Gemini MDJ (cdmpnext / i.MX23) that replaces `cdmp_next`. Goal: behaviour as close to
Pioneer's pro players as the hardware allows, with our own UI. Two design rules from the owner hold throughout: the
waveforms and the analysis come from the rekordbox export only (no analysis on the box), and a loaded track is never
buffered whole in RAM (the box has 64 MB; a pulled stick plays out the decode window only).

Everything here is built for the ARM926EJ-S (musl static, no FPU) by `../verify.sh` with zig 0.17.0; the cross-build
is deterministic, so a binary's hash identifies its sources. Nothing in this folder is ever flashed directly: the
firmware images are made by `../firmware/` and only the ones `../docs/RELEASES.md` lists as cleared may go on the unit.
Screenshots named below are in `../docs/images/`.

| folder | what |
|---|---|
| `src/` | the player (`/usr/bin/mdj_player` in a player image), libmad and dr_flac included: one program (below) |
| `boot/` | the checker and its wrapper: what init runs in a player image |
| `onbox/` | the other programs baked into images: the LAN daemon, the pre-flight probe, the input/output bring-up tools |
| `tests/` | every test, fuzzer and emulator; `tests/testdata/` the synthetic fixtures (no copyrighted audio) |
| `bench/` | CPU cost on the ARM926, instruction-exact under qemu-arm |
| `gen/` | the generators of `src/common/mdj_fonts.h` and `src/dj/mdj_sinc_table.h`, the letters drawn for this player, and what makes the list below |

## The player is one program
`src/mdj_player.c` is compiled as one piece, and includes all the rest. It holds the program's state (`app_t`), the
start of its threads, the decoder's loop, `main` and the main loop, and the contract with the checker. The `app_*.h`
in `src/dj/` are the other parts of that same program: they know its state, and nobody else can use one. The `mdj_*.h`
there (the deck, the tracks, the library, the sync, LINK) stand each for itself, but for the pieces of three of them
(`mdj_deck_*.h`, `mdj_library_*.h`, `mdj_src_*.h`), and `src/common/` is what a program without a deck could use as well.

Which file to open for what, and the way of a button's press through them: `../docs/DEVELOPING.md` §1. The threads,
the lock on the deck and a pass of the main loop: the head of `src/mdj_player.c`. How a note in the code is written:
`../docs/DEVELOPING.md` §4; the notes as they were before release A65 stand in git: in the maintainer's repository under the
tag `release-A64`, in the public one as they were at release A62, in that release's commit.

## The files
A line for each, which `gen/mkreadme.py` takes from the file's own first words: write it there, and run the script. What these lines said at
length until release A65 is in `../docs/record/player-readme-history.md`.

<!-- the list: gen/mkreadme.py makes it -->

### `src/`: where the player begins, and what is borrowed or stands beside it for the images' builders

| file | what it holds |
|---|---|
| `src/COPYING.soundtouch` | the licence of SoundTouch, whose TDStretch `src/dj/mdj_keylock.h` is a port of |
| `src/LICENSE.spleen` | the licence of Spleen, the letters in `src/common/mdj_fonts.h` |
| `src/atomics.c` | the `__sync_*` helpers of the on-box tools, whose threads share nothing through them: not atomic; and `memcpy`, `memmove`, `memset` by the word |
| `src/atomics_mt.c` | the same for the player and the probe, atomic: by the kernel's own compare-and-swap |
| `src/dr_flac.h` | dr_flac 0.13.4, the FLAC decoder (borrowed; what was changed in it says so there) |
| `src/mdj_player.c` | the player for the Gemini MDJ (i.MX23): the whole program begins here, with its state, its start, its main loop and its end |
| `src/mp3/` | libmad 0.15.1b, the MP3 decoder (borrowed; what was changed in it says so there) |

### `src/common/`: what a program without a deck could use as well: sound, threads, files, the screen, the buttons and lights

| file | what it holds |
|---|---|
| `src/common/mdj_audio.h` | the sound card through the kernel's own PCM ioctls: which card is the DAC, open, write and rewind it, the second output, the power-up |
| `src/common/mdj_aulog.h` | the audio thread's lines for the log: a ring that the main loop empties, for that thread never prints itself |
| `src/common/mdj_devguard.h` | the devices that the player never writes to, whatever path names them |
| `src/common/mdj_draw.h` | what is drawn into a frame: boxes, pictures, text; and the frame's way onto the panel, copied or flipped |
| `src/common/mdj_fb.h` | the screen: fb0 and its frame, the three ways by which a frame reaches the panel (flipped, copied, or drawn live), and the console's blank |
| `src/common/mdj_fonts.h` | bitmap fonts for the MDJ player UI |
| `src/common/mdj_fopen.h` | the one place through which every reader opens its files |
| `src/common/mdj_fsync.h` | a file on the stick replaced so that a pull at any moment leaves the old one or the new one, whole; and without sync() |
| `src/common/mdj_hatch.h` | the two ways by which the player gives the unit back to the stock app: SHIFT and EJECT held, or a marker on the stick |
| `src/common/mdj_input.h` | the buttons, the knobs and the jog as the driver gives them: the 43-byte record of /dev/keyb, taken apart |
| `src/common/mdj_job.h` | one way to run work beside the main loop: its thread, its state, the word that stops it, and when its results may be read |
| `src/common/mdj_jogring.h` | the display in the jog wheel's hub ("round VFD" in Gemini's code), through /dev/vfd: the platter's marker, the cue's marker, VINYL |
| `src/common/mdj_jpeg.h` | a small baseline-JPEG decoder in integers, for rekordbox's artwork (PIONEER/Artwork/…/aN.jpg), and its scaling to the screen's RGB565 |
| `src/common/mdj_keymap.h` | which button is which: the keys the player knows, their places on the panel's resistor ladders, and `MDJ_KEYMAP.txt`, which changes them |
| `src/common/mdj_keyval.h` | a file of key=value lines that a person may have changed: read line by line, its numbers taken and written by a table |
| `src/common/mdj_lights.h` | what the player sends to /dev/keyb: the button LEDs, the USB mux, the sound's power and mute; and which bit is which LED |
| `src/common/mdj_marks.h` | who holds the deck lock and what the audio thread may do, written at the functions for the compiler to hold |
| `src/common/mdj_net.h` | the network for whoever needs it: the port with its address, and a TCP connection on which every wait has a deadline |
| `src/common/mdj_now.h` | the player's one clock |
| `src/common/mdj_outclock.h` | the output clock: which frame of the source is heard now, and how long a change made now takes to be heard |
| `src/common/mdj_parts.h` | the one reader for what a file says about itself: its length, the parts it is made of, and the numbers in them |
| `src/common/mdj_recfile.h` | a recorder's memory, and the file into which it goes at the end |
| `src/common/mdj_rotary.h` | the BROWSE knob's counts, the false ones dropped |
| `src/common/mdj_stick.h` | which block devices the player tries for the USB stick, and in which order |
| `src/common/mdj_tclk.h` | true time: the kernel's clock, corrected by the sound chip's |
| `src/common/mdj_text.h` | a text letter by letter, for the screens and for the lists |
| `src/common/mdj_thread.h` | how the player starts a thread, how one is told to stop, and the pair by which threads share a word |
| `src/common/mdj_unit.h` | which unit this is: the types that the driver knows, the name on the front, and what goes by the type |

### `src/dj/`: the player: the program's parts (`app_*.h`), the deck, the tracks, the sync and LINK

| file | what it holds |
|---|---|
| `src/dj/app_audio.h` | the audio thread: a period rendered under the deck lock, then written to the sound card and its mirror |
| `src/dj/app_auout.h` | the output's life: the sound card powered up, written to, muted, lost and found again, opened with another buffer, and the digital output beside it |
| `src/dj/app_auperiod.h` | one period of the deck: rendered under the deck lock, and what the output clock and the latency probe have to know about it once it is written |
| `src/dj/app_beatpost.h` | our own beats for the others: what is to become of the next one, decided, and the beat thread told |
| `src/dj/app_beatsync.h` | BEAT SYNC, MASTER and KEY SYNC: the keys, true time, the deck put on the master's beat, and each start that waits for it |
| `src/dj/app_cover.h` | the browser's covers, and the frame's way to the panel: which way round, by which buffers, and the refresh measured |
| `src/dj/app_draw.h` | the screens as they are drawn (`app_draw`), the jog's display, the LEDs |
| `src/dj/app_input.h` | the buttons, the jog and the knobs: what a record of the driver does, on the 1 ms reader and in the main loop |
| `src/dj/app_keys.h` | which thread acts on which key, and what each key does |
| `src/dj/app_link.h` | LINK, the other player's stick: its library fetched and kept, and the two sources; and the browser's keys and knob |
| `src/dj/app_load.h` | the stick's writes, and the track: read, taken over, let go, and followed by the next one |
| `src/dj/app_loader.h` | a load as the main loop has it: asked for, refused, begun, and taken over when its job is done |
| `src/dj/app_loadjob.h` | a track let go, and a track read: by a job on the loader thread, within the memory that is left |
| `src/dj/app_pads.h` | the tempo fader, the cue points that the decoder keeps ready, a setting that has changed, and the hot cue bank |
| `src/dj/app_prolink.h` | Pro DJ Link: what we tell the network (our status, our next beat), what comes in, and the log's lines of each minute |
| `src/dj/app_report.h` | what the player writes down for its makers: the first-boot diagnostics, and the per-frame record |
| `src/dj/app_save.h` | the settings and the cue points written to the stick, and rekordbox's My Settings taken from it |
| `src/dj/app_screen.h` | the screen: the covers, the frame's way to the panel, the screens and the lights, and the records made of them |
| `src/dj/app_sim.h` | the player on a computer (--sim): a script of events played against its own functions, which the unit never runs |
| `src/dj/app_simcdj.h` | the simulator's other player on the network, a CDJ as far as SYNC can tell |
| `src/dj/app_simevent.h` | the simulator's events: a small function for each, and the table that knows them by their names |
| `src/dj/app_simrun.h` | a session of the simulator as it goes on: a block of sound at a time, the decoder's steps, a pass of the main loop, and the records that stand in for the panel |
| `src/dj/app_stick.h` | the stick: found, gone, mounted again; its keymap, its settings and its library taken |
| `src/dj/app_sync.h` | what the keys do to the deck, BEAT SYNC, and the network: Pro DJ Link and the LINK port |
| `src/dj/app_syncstep.h` | the network step, once a pass of the main loop: what has come in, the deck kept on the master's beat, and what goes out |
| `src/dj/app_walk.h` | TRACK SEARCH and CONTINUE: along the list that the loaded track came from |
| `src/dj/mdj_anlz.h` | a tag found in rekordbox's analysis files (.DAT, .EXT, .2EX), and the beat grid, the track's path, the MP3 seek table and the phrases read out of it |
| `src/dj/mdj_anlz_write.h` | the cue points written back into rekordbox's analysis files on the stick, as a CDJ does it, so that rekordbox and a CDJ find them there |
| `src/dj/mdj_art.h` | a track's cover as a small picture for the screens: its file found, decoded (`mdj_jpeg.h`) and scaled to RGB565 |
| `src/dj/mdj_beatclk.h` | the master's beat, as a clock of our own |
| `src/dj/mdj_cues.h` | hot cues, memory cues and loops out of a track's analysis files, and an entry as it is written back |
| `src/dj/mdj_deck.h` | the deck: what the keys and the platter do to the track, as on a CDJ-2000NXS2, and the sound that comes out |
| `src/dj/mdj_deck_beat.h` | where a frame stands in the beat, loops counted in beats, and a jump that waits for its place in the beat |
| `src/dj/mdj_deck_cues.h` | the cue points as a list: taken from the track, stored, deleted, called, counted down to, and handed on to be written back |
| `src/dj/mdj_deck_jog.h` | the hand on the platter: the CDJ's VINYL rule, scratch and nudge; and the keys that turn or move the track: reverse, beat jump, beat loop |
| `src/dj/mdj_deck_loops.h` | loops: the dip at each turn, as the CDJ has it; in, out and by beats, an end moved by the jog, halved, doubled, left and taken up again; and SLIP switched |
| `src/dj/mdj_deck_render.h` | the deck's sound, a period at a time, with its loops, slip, jumps and the stretcher; and which frame is heard just now |
| `src/dj/mdj_deck_state.h` | the deck: what it knows (`mdj_deck_t`), made and let go; what it is doing just now; SEARCH, the stretcher and the key shift set |
| `src/dj/mdj_deck_sync.h` | what BEAT SYNC does to the deck: a start kept silent until the beat, and the skip onto it |
| `src/dj/mdj_deck_transport.h` | PLAY/PAUSE, CUE and the hot cues |
| `src/dj/mdj_decprio.h` | the decoder thread's priority: it hurries only while the sound is about to run out |
| `src/dj/mdj_diag.h` | the diagnostics' system files: what the kernel, /proc, /sys and /dev say about a unit, copied to the stick |
| `src/dj/mdj_engine.h` | the playback clock, the beat grid, and the resampler that reads the track at any speed |
| `src/dj/mdj_framerec.h` | the per-frame record: what the screen, the decoder and the audio thread did at each frame of a session |
| `src/dj/mdj_jogrec.h` | the jog's recorder: every read of the control device in a session, to work on scratching at the desk |
| `src/dj/mdj_keylock.h` | the keylock (MASTER TEMPO, and what KEY SHIFT needs of it): SoundTouch's TDStretch in integer C |
| `src/dj/mdj_keyname.h` | the names of musical keys, classic ("Fm", "Bb", "F#m") and alphanumeric ("4A", "6B"), and how far a key is from another |
| `src/dj/mdj_knob.h` | the START and STOP TIME knobs of the MDJ-900 and MDJ-1000, on the CDJ-2000NXS2's scale |
| `src/dj/mdj_library.h` | the rekordbox library of a stick: `PIONEER/rekordbox/export.pdb` read into tracks, names, covers and playlists, sorted, and browsed |
| `src/dj/mdj_library_browse.h` | the browser: its levels, the playlists and their folders, the jump by letter, and its screen |
| `src/dj/mdj_library_read.h` | the rekordbox library read from `export.pdb`: tracks, names, covers, playlists, within the memory it may take; and sorted |
| `src/dj/mdj_link.h` | the LINK port between two players: the beacons by which MDJs know each other, and the stick's files, served and read |
| `src/dj/mdj_mp3.h` | MP3, read through libmad: an index of its frames, so that a seek is exact, and a time axis that is rekordbox's |
| `src/dj/mdj_mysetting.h` | rekordbox's My Settings on the stick: `PIONEER/MYSETTING.DAT`, `MYSETTING2.DAT` and `DEVSETTING.DAT` |
| `src/dj/mdj_nudge.h` | the jog's nudge as the CDJ-2000NXS2's own firmware does it: the tempo bends by how fast the rim turns |
| `src/dj/mdj_pcm.h` | the window: the track's decoded sound around the playhead, between the decoder and the clock |
| `src/dj/mdj_plnet.h` | the Pro DJ Link sockets, ports 50000, 50001 and 50002 on the LINK interface: when each datagram came, and the thread that sends our beats on time |
| `src/dj/mdj_prolink.h` | Pro DJ Link, the network protocol of Pioneer DJ / AlphaTheta players, mixers and rekordbox: the packets, the devices on the network, and the player-number claim |
| `src/dj/mdj_reader.h` | the 1 ms reader: a thread of its own that reads the buttons, the jog and the knobs |
| `src/dj/mdj_settings.h` | the player's settings: which there are, and their file on the stick, read and written |
| `src/dj/mdj_sinc.h` | the resampler's filter tables: windowed sinc, five banks of 65 phases with 16 taps each |
| `src/dj/mdj_sinc_half.h` | generated by `mksinc.py` --half: phases 0..32 of the five banks (`MDJ_SINC`, then `MDJ_SINC_AA`[0..3]) … |
| `src/dj/mdj_sinc_table.h` | generated by `mksinc.py` — 16-tap, 64-phase Kaiser(7) windowed sinc banks, Q14, unity DC gain per phase: `MDJ_SINC` cutoff 0.5 fs … |
| `src/dj/mdj_src.h` | a track's sound, read from its file: MP3, WAV, AIFF and FLAC behind one set of functions |
| `src/dj/mdj_src_flac.h` | FLAC, every frame in its place, also in a damaged file; `dr_flac` decodes one frame at a time |
| `src/dj/mdj_src_open.h` | what the player uses of a source: opened by what is in it, decoded, moved, gone with the stick and opened again |
| `src/dj/mdj_src_pcm.h` | a source of sound (`mdj_src_t`), and WAV and AIFF read by our own reader |
| `src/dj/mdj_sync.h` | BEAT SYNC and MASTER between players: who is the tempo master, and at which tempo a synced deck runs |
| `src/dj/mdj_syncsum.h` | how well we follow the master: measured all the time, said in one line of the log every ten seconds |
| `src/dj/mdj_ui.h` | the deck's screen, 480x272: title and artist, BPM, key and pitch, the waveform with its beats and cues, the overview, the time, the hot cues |
| `src/dj/mdj_wave.h` | rekordbox's waveforms, read out of a track's analysis files and drawn: the overview of the whole track, and the detail that scrolls past the playhead |

### `boot/`: what init runs in a player image: the checker and its wrapper

| file | what it holds |
|---|---|
| `boot/checker_wrapper.sh` | what inittab runs, as `/usr/bin/cdmp_next_checker.sh`: the checker, and should that ever end, the stock app from there on |
| `boot/mdj_checker.sh` | what decides at boot between the stock app and our player, by the marker on the stick, and watches the player |

### `onbox/`: the other programs in the images

| file | what it holds |
|---|---|
| `onbox/mdj_input_test.c` | a bring-up tool: what the buttons, the jog and the knobs say (`/dev/keyb`), and which key a press means |
| `onbox/mdj_netd.c` | the LAN debug daemon: a shell, the log as it comes, files, a new player without a flash; off unless `MDJ_NET` is on the stick |
| `onbox/mdj_output_test.c` | a bring-up tool: every light, one after the other, and the jog's display |
| `onbox/mdj_probe.c` | the pre-flight of the instrumentation image: does a program of our toolchain run on the unit, and does its kernel do what the player needs |

### `tests/`: the tests, what they are made of, and the gate's checkers of this folder; what each proves: `../docs/gate-checks.md`

| file | what it holds |
|---|---|
| `tests/anlz_odd.py` | ANLZ fixtures the gate's C tools cannot make, for the S6 load check |
| `tests/anlz_read.c` | native (ARMv5) rekordbox analysis reader |
| `tests/arm_audit.c` | compile-only translation unit that pulls in every hot header and references the per-sample / per-pixel paths … |
| `tests/art_check.py` | generate JPEG variants with Pillow, decode them with `art_test` (`mdj_jpeg.h`) and compare against Pillow's decode |
| `tests/art_test.c` | the JPEG decoder (`mdj_jpeg.h`) and artwork scaler against reference decodes |
| `tests/atomics_test.c` | the player's `__sync` helpers are atomic |
| `tests/audio_safety_test.c` | two audio paths that reach what is plugged into the unit: AUD-6 the S/PDIF mirror's writes never block the real-time audio thread |
| `tests/aulog_test.c` | the real-time audio thread never calls stdio: its lines go to the main loop |
| `tests/aurules_test.c` | the player's own `audio_thread` (`src/dj/app_audio.h`), held to ten rules on a stand-in sound card |
| `tests/axis_test.c` | does the player's MP3 time axis (`mdj_mp3.h`, `MDJ_MP3_TRIM_REKORDBOX`) match rekordbox's? |
| `tests/backspin_check.py` | the CDJ's VINYL rule around the hand, through the player, against the CDJ's model |
| `tests/backspin_test.c` | the CDJ-2000NXS2's VINYL rule around the hand and its ramps in the deck |
| `tests/badlen_test.c` | lengths no file should have |
| `tests/beat0_check.py` | the phantom first beat |
| `tests/beat_thread.h` | what `plnet_test` and `beatwait_test` share: a beat posted to the beat thread (`src/dj/mdj_plnet.h`, included before this), its arrival at the other side … |
| `tests/beatclaim_test.c` | a beat the beat thread has already taken is never counted as superseded, nor sent twice: `mdj_plnet.h`'s claim word … |
| `tests/beatclk_test.c` | our clock of the master's beat (`src/dj/mdj_beatclk.h`) and what the log says of it (`src/dj/mdj_syncsum.h`), alone |
| `tests/beatplan_test.c` | what is to become of our next beat for the other players (`src/dj/app_beatpost.h`): `app_beat_decide` by a table of cases, `app_beat_note`, which writes the plan down … |
| `tests/beatwait_test.c` | the Pro DJ Link beat thread sleeps between beats whatever its wait returns |
| `tests/bigfont_test.c` | the big font (`MDJ_F_BIG`, Spleen 16x32) has glyphs only for what the player draws in it (`gen/mkfonts.py`'s `BIG_HAS`, the image's room): the BPM ("%u.%02u") … |
| `tests/bigpdb.py` | a synthetic `export.pdb` of many pages: made-up names only, nothing of anyone's library |
| `tests/boot_harness.sh` | the boot emulator shared by `checker_test.sh` (fixed scenarios) and `boot_soak.py` (randomised boots), FINDINGS Addendum 42 |
| `tests/boot_mock.c` | the stand-in player for `checker_test.sh` and `boot_soak.py` |
| `tests/boot_soak.py` | randomised boots of `mdj_checker.sh` in the boot emulator, checked against an independent model of its policy |
| `tests/calldip_check.py` | CUE/LOOP CALL and the loop-repeat dip through the player, against the CDJ-2000NXS2's own program as measured in its emulator … |
| `tests/calldip_test.c` | CUE/LOOP CALL and the loop-repeat dip as the CDJ-2000NXS2 does them: `src/dj/mdj_deck.h`'s `mdj_mem_call` and `mdj_dip_*` … |
| `tests/cdj_cues.h` | what a CDJ writes itself when a point is saved, deleted or stored on it: the cue tags of the .DAT and of the .EXT after each step, every byte of them … |
| `tests/check.h` | how a test of this folder says what it has found: a line for each check, and the verdict as its last line |
| `tests/checker_test.sh` | the boot emulator for `mdj_checker.sh` |
| `tests/clang_check.py` | rules about the player's source that the compiler holds: clang (zig's) judges every path through it, run by a test or not |
| `tests/coast_check.py` | what the platter's drive leaves out, through the player |
| `tests/crc_table_test.c` | the CRC lookup tables computed when the program starts instead of compiled in (the image's room): `dr_flac`'s CRC-8 (0x07) and CRC-16 (0x8005) tables … |
| `tests/crc_tables.dat` | the CRC tables as dr_flac and libmad ship them, for `tests/crc_table_test.c` |
| `tests/csrc.py` | the player's C source as its words: one statement a line, each with the function it stands in |
| `tests/cues_test.c` | cue/loop write-back (`mdj_anlz_write.h` + `mdj_deck.h` memory/export) against the real rekordbox exports |
| `tests/deck_beside.py` | two versions of the deck side by side: the same random play on both, and what is not the same is said by its name |
| `tests/deck_check.py` | the deck as the DJ meets it: the faults that writing the manual for DJs turned up, and what its owner decided about the deck |
| `tests/deck_faults.py` | the deck's tests, tested: each part of each fix taken out by itself, and the test that must notice |
| `tests/deck_fields.h` | all that the deck knows (`mdj_deck_t`), field by field with its name, and all that it answers |
| `tests/deck_rules.h` | what holds of the deck at any moment, whatever was pressed before: what a deck that plays may be in, and what one that has stopped may still hold |
| `tests/deck_test.c` | behavioural tests for `mdj_deck.h` against CDJ semantics (host, no hardware) |
| `tests/deckplay_test.c` | the deck's random play: its keys, the hand on the platter, BEAT SYNC, a pulled stick and what the main loop does to it, in any order and at any moment |
| `tests/deckskip_test.c` | what BEAT SYNC asks of the deck, by the deck's own render of a loud sound, to the sample |
| `tests/decksnap_test.c` | the UI's copy of the deck |
| `tests/decprio_test.c` | the decoder thread's priority |
| `tests/devstart_shim.c` | an `LD_PRELOAD` stand-in for the unit's devices, for `tests/devstart_test.py` |
| `tests/devstart_test.py` | the device path's start, in order, on stand-ins |
| `tests/diag_test.c` | the first-boot diagnostics' sysfs reader leaves `cpuinfo_cur_freq` unread |
| `tests/display_safety_test.c` | the two display failures a takeover can leave behind, and the devices an option may name in place of a display or control device, and the frame's way to the panel … |
| `tests/ended.c` | a test that ends the way it is told to: what `verify.sh`'s run64 is itself tested on |
| `tests/farjump_test.c` | far hot cue jumps |
| `tests/files_check.py` | where the player's files lie, and who may include whom |
| `tests/filesize_check.py` | no `long` for a size or a place in a file |
| `tests/fillorder_check.py` | a far hot cue and a big backspin 1, 2 and 3 s after it, then reverse play from a whole window, through the player |
| `tests/fillorder_test.c` | the decoded window's fill order after a jump and the decoder's urgency, Gemini's way |
| `tests/flac_make.h` | a FLAC of a made-up sound, written here |
| `tests/flac_test.c` | a damaged FLAC plays what is left of it, each part in its own place, and what is missing is silence |
| `tests/framerec_test.c` | the per-frame record |
| `tests/frames_check.py` | the screen copied to the panel only where it changed (test player C; `mdj_fb.h`'s `mdj_fb_copy`) |
| `tests/grid_test.c` | the beat grid around a track's first beat, and who goes by it on a deck: QUANTIZE, BEAT JUMP |
| `tests/hatch_test.c` | the player's ways back to the stock app (`mdj_hatch.h`) and the GPIO-button polarity they rest on (`mdj_input.h`), FINDINGS Addendum 42 |
| `tests/input_tool_check.py` | `mdj_input_test` (`onbox/mdj_input_test.c`, the bring-up tool BRINGUP §6a step 3a asks the owner to run and send) fed a file of 43-byte /dev/keyb records instead of the … |
| `tests/job_test.c` | `mdj_job.h`, the one way the player runs work beside its main loop: the LINK library job and the loader both run through it … |
| `tests/jog_test.c` | the jog center display driver (`mdj_jogring.h`) without hardware |
| `tests/jogrec_check.py` | the jog recorder's file from `tests/testdata/sim_jogrec.txt`, read from the format in `player/src/dj/mdj_jogrec.h`'s header comment (not from the writer's code) … |
| `tests/jogrec_test.c` | the jog recorder |
| `tests/jumpplan_check.py` | the jump plan through the player: `tests/testdata/sim_jumpplan.txt`'s log … |
| `tests/jumprace_test.c` | hot cues and RELOOP pressed on the panel while the deck plays, QUANTIZE on: the player's own 1 ms reader, its own audio thread and its main loop at once |
| `tests/jumpwait_test.c` | with QUANTIZE a hot cue and RELOOP wait for their place in the beat, and a halved loop plays its beat out, as on a CDJ-2000NXS2 … |
| `tests/keylock_test.c` | the keylock, driven as the deck drives it (`mdj_deck.h`: a block at a time, push while need() > 0, at most `MDJ_KL_MAX_PUSH` a push, then pull what the block still needs) |
| `tests/knob_check.py` | the START and STOP TIME knobs through the player, from `tests/testdata/sim_knob.txt`'s log (--unit 0x0d) or `sim_knobunit.txt`'s two (--unit 0x0d and 0x15) |
| `tests/knob_test.c` | the START and STOP TIME knobs on the CDJ-2000NXS2's scale |
| `tests/ladder_test.c` | the buttons as the driver reports them: three resistor ladders, decoded by `mdj_keymap.h` |
| `tests/lateness.h` | how late a master's beat packets are: the models that `tests/two_units.h` and `tests/beatclk_test.c` share |
| `tests/ledproto_test.c` | the /dev/keyb output protocol of `mdj_lights.h` against what the driver does: the 14-byte record … |
| `tests/leds_check.py` | the MDJ-900's LEDs from the player's state (test player C: `mdj_lights.h`'s map for unit types 0x0d/0x05, measured on the first unit, and `app_draw.h`'s `app_led_state`) |
| `tests/lib_test.c` | the library parser (`mdj_library.h`) on a real `export.pdb`: every row it keeps, printed so two builds can be compared (--dump), and the arrays sized to the rows found |
| `tests/libcut_test.c` | a library cut short says so, on the screen and in the log |
| `tests/libpin.py` | the facts of Sander's library that the gate checks, kept out of the tree's text |
| `tests/libram_test.c` | the library's load and sorts take no heap block but the parse's own arrays |
| `tests/libscan.py` | the gate's own files name nothing of Sander's library |
| `tests/limits_test.c` | nothing in a file, nor what the other player says of one, uses up the memory |
| `tests/link_test.c` | the LINK port module (`mdj_link.h`) on the loopback interface: the beacon wire format, two players' UDP beacons and ping/pong, and the file service … |
| `tests/linkhold_test.c` | test player 6i: the LINK source through the other player's silences and its loss, and the network while a load reads from its stick … |
| `tests/linkreply_test.c` | the LINK file service sends a READ's reply in one piece |
| `tests/linksort_test.c` | the other player's library is sorted on the LINK job's thread, not on the main loop |
| `tests/loadoff_test.c` | test player 6k: a track's load off the main loop, and BACK held |
| `tests/lockalloc_test.c` | nothing is allocated or freed while the deck lock is held |
| `tests/loopbeat_check.py` | our beat packets inside loops, from the sim's trace of `tests/testdata/sim_loopbeats.txt` … |
| `tests/looppull_check.py` | a loop pulling the playhead onto its in-point inside a render, and the beat there sent … |
| `tests/mad_layers_test.c` | libmad as the player builds it decodes Layer III only (`src/mp3/frame.c`, `synth.c`: MODIFIED for the MDJ player) … |
| `tests/marks_calls.h` | what the audio thread may ask of the system, each named once |
| `tests/mdj900_check.py` | the MDJ-900's buttons in the player (test player part B: the panel's layout as the defaults of unit types 0x05/0x0d, its SHIFT layer, and the functions the layout needed) |
| `tests/mirror_test.c` | the S/PDIF mirror of `src/common/mdj_audio.h` against a model of the two cards on one simulated clock, as the stock 2.6.31 kernel runs them |
| `tests/mp3alloc_test.c` | `mdj_mp3_open` with an allocation refused |
| `tests/mp3seek_test.c` | sample-accurate seeking of `mdj_mp3.h` on real files: 300 random seeks (plus the edges) must reproduce the sequential decode bit-exactly |
| `tests/mysetting_test.c` | rekordbox My Settings files: parse rekordcrate's reference export (every field against the values its Rust definitions decode), reject a corrupted CRC … |
| `tests/netclient_test.py` | the PC client (`tools/mdj_net.py`) end to end against a real `mdj_netd` on loopback |
| `tests/netd_test.py` | exercises `mdj_netd` end to end over loopback: the file service (PING/PUT/GET/LS), the log stream, the beacon, a framebuffer screenshot against a known buffer … |
| `tests/netns_pair.py` | two network namespaces joined by a cable, for the Pro DJ Link interop test: a veth pair whose ends are both called eth0 (what the player looks for) … |
| `tests/nocomm_shim.c` | the stock kernel's /proc for a host build of `mdj_netd` (`LD_PRELOAD`): Linux 2.6.31, the unit's, has no /proc/PID/comm (2.6.33 added it) … |
| `tests/noinline_check.py` | the player's shared helpers stay out of line |
| `tests/nudge_check.py` | `tests/testdata/sim_nudge.txt` through the player: - one level: test player 6b's level switch is gone (Q174) … |
| `tests/nudge_test.c` | the jog's nudge as the CDJ-2000NXS2's own firmware does it |
| `tests/odd_tracks.py` | tracks that are not the usual ones, loaded by the whole player in its simulator |
| `tests/old_rules.h` | two older rules for when the decoder hurries, for the tests that set the player's own beside them (`src/dj/mdj_decprio.h`; `fillorder_test`, `farjump_test`) |
| `tests/one_unit.h` | one unit for a test: the player's own functions (`src/mdj_player.c` included whole, its main renamed), and what surrounds them on the unit stood in for |
| `tests/only_tests.h` | what only the tests and the benches ask of the player's files: small functions that the player itself does not need, each under the name of the file that it belongs to |
| `tests/outclock_test.c` | where the DAC is, against a simulated output with ALSA's semantics … |
| `tests/parser_fuzz.c` | mutates the real stick files (truncation, byte flips, absurd lengths, garbage blocks) and feeds them to every parser … |
| `tests/parts_test.c` | the one reader for a file's length, its parts and its numbers |
| `tests/pass_faults.py` | the tests of the player's real main, tested: a line of its pass, of its start or of its end taken out or changed, and the test that must notice |
| `tests/pass_test.c` | one pass of the main loop on the unit, `app_unit_pass`, with the player's own functions behind it |
| `tests/pause_check.py` | the CDJ's audible pause through the player, against the CDJ-2000NXS2's own rule as measured in its emulator and read in its code … |
| `tests/pause_test.c` | the CDJ's audible pause: `src/dj/mdj_deck.h`'s `mdj_stut_*` against the CDJ-2000NXS2's own rule … |
| `tests/pcap_extract.py` | the Pro DJ Link datagrams of packet captures, one per line, for `tests/prolink_test.c` and `tests/sync_test.c` |
| `tests/pdb_read.py` | parse a rekordbox DeviceSQL `export.pdb` and extract the library |
| `tests/plnet_test.c` | the Pro DJ Link sockets and the beat thread on the loopback interface: kernel receive times, and beats that leave at the time they were posted for … |
| `tests/preroll_test.c` | the cue pre-rolls of test player 6f and the VINYL lights' readiness |
| `tests/principles_check.py` | the principles of AGENTS.md that a count over the player's source can hold |
| `tests/probe_tick_shim.c` | an `LD_PRELOAD` library for a host build of `onbox/mdj_probe.c` (`tests/probe_tick_test.py`): the unit's `sched_yield`(), and, for the tests of the probe's watchdog … |
| `tests/probe_tick_test.py` | `onbox/mdj_probe.c`'s `ring_barrier` under a model of the unit's scheduler and the probe's watchdog line (the unit's first report, 2026-11-07) … |
| `tests/prolink_interop.py` | the player on a real network against another Pro DJ Link player |
| `tests/prolink_test.c` | the Pro DJ Link codec and the player-number claim |
| `tests/prolink_twoaddr.py` | the player on Pro DJ Link when its interface has more than one address |
| `tests/pyrb_read.py` | every .DAT and .EXT of the folder read by pyrekordbox, a reader that is not ours: all its tags, and in its cue tags as many entries as they say |
| `tests/rdmain_test.c` | the player's own input path, its real functions |
| `tests/reach_check.py` | what the player's threads can reach: gcc writes down who calls whom (-fcallgraph-info) |
| `tests/reader_test.c` | the 1 ms reader |
| `tests/readers_test.c` | what the player's readers make of a file, as numbers that can be compared |
| `tests/real_dir.py` | lays out `verify.sh`'s `MDJ_REAL` directory from the real-track corpus (mdj900-real-tracks/: tracks/, `rekordbox_sidecars/`, `cover_art/`) and the stick's `export.pdb` … |
| `tests/real_tracks.py` | finds the gate's three real tracks in an `MDJ_REAL` folder by what they are, not by their names |
| `tests/refresh_retry_test.c` | the panel's refresh measured again |
| `tests/replace_order.py` | the order in which the player replaces a file on the stick, read from a qemu-arm -strace of the ARM player |
| `tests/resample_test.c` | the two interpolators of `mdj_engine.h` against an analytic reference … |
| `tests/rotary_test.c` | the BROWSE knob's false counts dropped, on a synthetic knob modelled on what the MDJ-900 gave in test player 3's session (no recording of the unit is used here) … |
| `tests/rq_table_test.c` | libmad's Layer III requantization table, computed at start-up since Addendum 55 (`src/mp3/layer3.c`, `mdj_rq_table_init`) instead of compiled in … |
| `tests/savejob_test.c` | what goes to the stick is written by a job (`dj/app_save.h`), and nothing else of the player waits for it |
| `tests/savesync_test.c` | one of two players saves a hot cue onto a slow stick, and the other is in SYNC with it, or is its MASTER |
| `tests/scratch_test.c` | the scratch feel, measured |
| `tests/screens.py` | the picture book of the player's screens: drawn by the player, compared with what Sander approved, and read |
| `tests/screens_faults.py` | the picture book's test tested, for `tests/screens.py`: faults painted into finished pictures |
| `tests/screens_page.py` | the page Sander judges the screens on, for `tests/screens.py` |
| `tests/screens_pic.py` | the pictures of the screens as files and as pixels, for `tests/screens.py` |
| `tests/screens_read.py` | the second look at a picture, for `tests/screens.py`: it does not know the approved pictures |
| `tests/screens_sim.py` | runs the sessions of `testdata/screens.txt` on the player's simulator, for `tests/screens.py` |
| `tests/screens_stick.py` | the sticks the pictures of the screens are drawn from |
| `tests/seen.h` | is this text on the screen? |
| `tests/sessions.py` | two players play every scripted session, and what comes of it is compared: the sound, the log, the pictures, the exit code |
| `tests/settings_test.c` | the settings' file on a stick, as release A64 has written it: read, and written again byte for byte |
| `tests/sinc_table_test.c` | the resampler's windowed-sinc banks, made when the program starts (half of them mirrored), (`src/dj/mdj_sinc.h`, `mdj_sinc_init`), are `gen/mksinc.py`'s tables … |
| `tests/single_open_shim.c` | an `LD_PRELOAD` stand-in for the control driver's open rule, for host tests |
| `tests/single_open_test.sh` | the player's device path against the control driver's single-open rule |
| `tests/slip_check.py` | reads the `MDJ_SIM_TRACE` lines of a sim run of `tests/testdata/sim_slip.txt` and checks SLIP PAUSE: PLAY in slip mode holds the position while the shadow runs on … |
| `tests/slipkeys_test.c` | SLIP, the hot cues, the loop keys and REV as a CDJ-2000NXS2 has them |
| `tests/soak.py` | a long random session for the sim (`mdj_player` --sim ...): N minutes of playback with the events a DJ produces, in a reproducible order (--seed) |
| `tests/soak_run.py` | the long diagnostic run: builds the host player, generates the sessions with `soak.py` and judges them |
| `tests/soak_seeds.py` | soak BREADTH: the canonical soak (`soak_run.py`) runs one random DJ hour per mode (seed 1 track, seed 2 library) … |
| `tests/source_check.py` | the source buttons and the browser's levels on the MDJ-900 |
| `tests/source_words.py` | what must stand in the player's source, and what may not |
| `tests/span_test.c` | the clock's runs: `mdj_clock_render`'s copy at exactly 1.0 from a whole frame (`mdj_pcm_span1`) and its 16 taps from a run of the ring (`mdj_pcm_span`) … |
| `tests/src_fuzz.c` | a corrupt or truncated audio file on a DJ's stick must never crash the player, only be rejected or play as garbage |
| `tests/src_test.c` | `mdj_src.h`: WAV / AIFF readers against files this test writes itself (every sample width, float, mono, little/big endian, AIFF-C 'sowt', `WAVE_FORMAT_EXTENSIBLE`) … |
| `tests/stack_paint.h` | how deep each of the player's stacks really goes |
| `tests/stall_check.py` | our beat packets against when the beats are heard, from the sim's trace with `MDJ_SIM_TRACE`=1 and `MDJ_SIM_BLOCKS`=1, on the stick layout |
| `tests/stall_gen.py` | writes `tests/testdata/sim_stalls.txt` (plain), `sim_stalls_loop.txt` (loop), `sim_trim.txt` (trim), `sim_claim.txt` (claim), `sim_seams.txt` (seams) or `sim_kssteps.txt` (kssteps) … |
| `tests/stick_swap.sh` | a cue write-back session (the host sim, --save-cues) on the stick copy STICK, laid out like the USB stick, whose files change at one point of the session … |
| `tests/stick_test.c` | the player's walk over the USB stick's block devices, on a fake sysfs: every sd* disk in name order, partitions in number order, the whole disk only when it has none … |
| `tests/stickmount_test.c` | the stick fixes of release A59's second step: the ninth review's stick-1 and stick-2 and the eighth review's critic-2 |
| `tests/stickwrite_test.c` | the player's own stick write paths, driven as the device drives them |
| `tests/stream_test.c` | MP3 -> libmad -> PCM window -> deck, the real player's audio path, on the host |
| `tests/sync_check.py` | checks the trace of `tests/testdata/sim_sync.txt` (`MDJ_SIM_TRACE`=1): BEAT SYNC / MASTER / KEY SYNC over Pro DJ Link |
| `tests/sync_faults.py` | the sync's tests, tested: each part of the sync taken out by itself, and the test that must notice |
| `tests/sync_test.c` | BEAT SYNC / MASTER (`mdj_sync.h`) over Pro DJ Link … |
| `tests/syncclock_test.c` | BEAT SYNC between two units, on the units' own slow clocks |
| `tests/syncdeck_test.c` | a synced deck as the DJ meets it: brought onto the beat, started, nudged, looked at |
| `tests/syncnet_test.c` | three of our players on one network: who hears what of whom, and what becomes of MASTER when two players have one number |
| `tests/syncsum_check.py` | the line that says every ten seconds how well we follow the master |
| `tests/synth_stick.py` | a synthetic rekordbox stick: nothing of anyone's library, only tests/testdata/'s synthetic fixtures and made-up names |
| `tests/syscall_audit.py` | every syscall the ARM binaries issue must exist on the box's Linux 2.6.31, OR be one musl 1.2.5 falls back from on -ENOSYS |
| `tests/tclk_test.c` | true time from the kernel's clock |
| `tests/text_check.py` | a name from the export to the screen and into its place in the lists; and the deck of a track without an analysis |
| `tests/text_order.py` | the order of names in the player's lists, worked out without the player, for `tests/text_check.py` and the picture book's second look |
| `tests/text_test.c` | the player's own text, list and strip functions, asked one question a line by `tests/text_check.py`, which has the answers from elsewhere |
| `tests/thread_stack_test.c` | a thread of the player's has the stack of `mdj_thread.h`, not the library's default, because every page of it is locked in RAM on the unit |
| `tests/transport_check.py` | reads the log of `tests/testdata/sim_transport.txt` as `verify.sh` runs it (--unit 0x0d, `MDJ_SIM_TRACE`=1, the synthetic 128 BPM track) and checks test player 4's deck fixes … |
| `tests/transport_test.c` | four transport fixes of test player 4 in the deck, from the DJ review: [1] CUE held, PLAY pressed (TRANSPORT-1): the preview plays on from where it has got to … |
| `tests/tsan.supp` | ThreadSanitizer suppressions for the MDJ player |
| `tests/tsan_test.c` | the window of decoded sound (`mdj_pcm.h`) under ThreadSanitizer, handed from the decoder to the audio thread as in the player: without a lock |
| `tests/two_units.h` | two units in one process, both running the player's own code against modelled hardware |
| `tests/ui_test.c` | renders deck + browse screens from a real ANLZ .EXT/.DAT + `export.pdb` into PPM |
| `tests/walk_test.c` | TRACK SEARCH and CONTINUE pass over the tracks that cannot be played, the device's way: the player whole, its loader thread, the main loop's pass as main makes it … |
| `tests/wav_make.h` | a WAV of a made-up sound, written here: what the tests of the window share … |
| `tests/ways_test.py` | the ways into the player's real main, through its loop and out again, on a pretend unit: each has to end so that the unit finds its way back to the stock app |
| `tests/ways_unit.c` | a pretend unit around the player's real main, for `tests/ways_test.py`: the buttons, the screen, the sound card, a stick and the network port of an MDJ-900 |
| `tests/screens/` | the pictures of the screens that Sander approved, and their list (`tests/screens.py`) |
| `tests/testdata/` | what the tests read: made-up tracks, sticks and sessions, and the lists of facts and planted mistakes (its own `README.md`) |

### `bench/`: what the player costs on the ARM926, counted instruction by instruction under qemu-arm

| file | what it holds |
|---|---|
| `bench/armcount.sh` | exact ARMv5 instruction counts for a player binary under qemu-arm … |
| `bench/brbench.c` | the library's and the browser's costs as the player has them, for the gate's CPU budget |
| `bench/cpu_bench.c` | the player's CPU cost, one subsystem at a time, in a form that can be counted instruction-exactly under qemu-arm (`bench/armcount.sh`) or timed on the host … |
| `bench/periodmax.c` | the largest period's executed ARM instructions in a qemu-user `-d exec,nochain,in_asm` log, split at a marker function's entry |
| `bench/tbcount.c` | aggregate a qemu-user `-d exec,nochain,in_asm` log into executed-instruction counts |

### `gen/`: the generators of the tables and letters in `src/`

| file | what it holds |
|---|---|
| `gen/letters.txt` | The letters Spleen 2.1.0 does not have, or not well enough, for `gen/mkfonts.py` |
| `gen/mkfonts.py` | generate `mdj_fonts.h`, the player's letters, from Spleen 2.1.0's BDF files and `gen/letters.txt` |
| `gen/mkreadme.py` | the list of the player's files in player/README.md: a line for each, taken from the file's own first words |
| `gen/mksinc.py` | generate `mdj_sinc_table.h`: 16-tap, 64-phase Kaiser-windowed sinc interpolation banks in Q14 for `mdj_engine.h`'s high-quality resampler … |

<!-- the end of the list -->

## Sim mode (no hardware)
`mdj_player --sim OUT.raw SCRIPT --track T.mp3 T.DAT T.EXT` (or `--stick DIR` for a stick-shaped directory) runs a
scripted session on the host — every control, the screens (`--shots DIR`), the jog display (`--jog FILE UNIT`), any unit
profile (`--unit 0x15` is an MDJ-500; it applies the unit type's keymap defaults after the stick's `MDJ_KEYMAP.txt`, as
the device does: Addendum 58 review F6) — and writes the audio. Addendum 58 and its review add the events STALL and
JITTER (the output clock), POSTLATE and SLOWPASS (the beat thread between a pass's decision and its post) and LADDER
(raw ladder records), `MDJ_SIM_PERIOD` (the render block, 32 up to the default; 96 gives the device's 2.2 ms passes) and
`MDJ_SIM_ROFAIL=n` (the next n read-only remounts fail with EIO); the sim's beat thread is a stand-in that takes the
player's posts from the real mailbox. Since the eighth review `MDJ_SIM_RWFAIL=errno` fails every read-write remount with
that errno (13 = EACCES, what the unit's kernel gives a write-protected stick; an NTFS stick's read-write remount
succeeds there and leaves it read-only, which `tests/stickwrite_test.c` models by answering the player's `mkdir`: the
ninth review's stick-3), read at each remount so a leg can end it; and in a sim `app_stick_remount` takes the stick's
own USB state as the mount attempt's answer, as `app_stick_probe`'s sim branch always has, so a leg can drive both its
arms (the long-EJECT path, and the stick treated as removed). `--sim OUT` may be a file or `/dev/null`, never another
memory or MTD device, and the screenshots under `--shots` are files too. `MDJ_SIM_REF=ref.raw` makes it check its own
output against a sequential decode, sample for sample. The scripts are in `tests/testdata/sim_*.txt`; `tests/soak.py`
makes hour-long random ones. Since test player 6a (FINDINGS Addendum 78) the raw records (BUTTONS, LADDER, DELTAS, the last with an
optional touch level: `DELTAS rotary jog [touched]`) go through the 1 ms reader's per-read step and then the main loop's pass over its
mailbox, as on the unit; `MDJ_SIM_DRAIN=block` takes the mailbox once a render block instead (a slow main loop: the order
through it), `MDJ_SIM_RDTRACE=1` logs which keys the reader acted on at once and each feed of the jog, and `JOGREC 1/0` stands
for the jog recorder's flag file (its file goes beside the shots). Since release A64 `NOSOUND 1/0` stands for the audio thread's
word that the output is lost, or back again (FINDINGS Addendum 102 §3). Build:
`gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o mdj_player src/mdj_player.c src/mp3/{bit,fixed,frame,huffman,layer12,layer3,stream,synth,timer,version}.c -lpthread -lm`.

## On the unit
Only through `../docs/BRINGUP.md`, in its order, and only with images `../docs/RELEASES.md` lists as cleared. The
instrumentation image runs the pre-flight (`onbox/mdj_probe.c`, the checker's dry run). With the add-on
(`../docs/BRINGUP.md` §5), `MDJ_DIAG` on the stick records the input and LED maps, and
`onbox/mdj_input_test` / `onbox/mdj_output_test` take `/dev/keyb` while `/tmp/mdj_hold` exists. The MDJ-900's buttons,
lights, jog and knobs are measured and in the player (`../docs/HARDWARE-ABI.md`). Still open there: a second unit's
exact readings, and what `../docs/BRINGUP.md` §6a, §6b list. On the other models: keymap, LED map, LCD geometry,
jog-display orientation, the pitch fader's range (`PITCH=min:centre:max` recalibrates).

## Verification
`../check.sh` runs every test that needs nothing but this repository, with one command and without root. The whole run:
`bash ../verify.sh STOCK.gci export.pdb ANLZ.EXT ANLZ.DAT` rebuilds and checks everything, including every test
listed above on the host, as 32-bit (ILP32) binaries and as ARMv5 under qemu-arm, and the list above. With
`MDJ_REAL=dir` it also runs the real-file checks: each of the three tracks' `dir/STEM.{mp3,DAT,EXT,2EX}` (found by `tests/real_tracks.py`), `dir/a46[_m].jpg`,
`dir/a179[_m].jpg`, and `dir/stick/` laid out like the USB stick (`PIONEER/rekordbox/export.pdb`, `PIONEER/USBANLZ/...`,
`PIONEER/Artwork/...`, `Contents/...`). `tests/real_dir.py CORPUS export.pdb dir` makes that directory from the
real-track corpus (`mdj900-real-tracks/`) and the export (FINDINGS Addendum 46).

## Next
What comes next stands in `../HANDOVER.md` §9 (in the public copy: `../docs/DEVELOPING.md` §10).

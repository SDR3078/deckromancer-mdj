# Deckromancer: the manual for DJs

For the Gemini MDJ-900 with release A65 of the player, which has run on two of them since 27 December 2026. Other models:
chapter 8.

Deckromancer is not made, endorsed or supported by Gemini, Pioneer DJ or AlphaTheta; the names are their trademarks.

Chapters: [1. In one minute](#1-in-one-minute) · [2. The front panel](#2-the-front-panel) · [3. The screen](#3-the-screen) ·
[4. Two units together](#4-two-units-together) · [5. Settings](#5-settings) ·
[6. When something goes wrong](#6-when-something-goes-wrong) · [7. What differs from a CDJ](#7-what-differs-from-a-cdj) ·
[8. The other units](#8-the-other-units)

## 1. In one minute

**What it is.** Deckromancer is new player software for Gemini MDJ units. It reads the USB sticks you make with rekordbox
and behaves like a Pioneer CDJ. Gemini's own software stays on the unit. Your stick decides which of the two starts.

**What you need**
- An MDJ-900 that has the player on it. Putting it there is for testers only so far: the guide [BRINGUP.md](BRINGUP.md) says how,
  step by step. Read the front page, [README.md](../README.md), first.
- A USB stick in the FAT32 format. The player does not read exFAT.
- Music that rekordbox has analysed and exported to that stick: MP3, WAV, AIFF or FLAC. AAC files (.m4a) do not play. What you
  miss on a track without the analysis is in chapter 3.
- An empty folder named exactly `MDJ_PLAYER` on the stick, next to the folders `PIONEER` and `Contents`.
- No more than 4,096 tracks of 2,048 artists, and 256 playlists (folders count too) with 2,048 tracks each and 16,384 together.
  The rest is left out, and the screen says so.

**Start.** Put the stick in first, then switch the unit on. Gemini's logo comes up as always. After about half a minute you
read `Turn BROWSE to pick a track`. From then on you can change sticks; the next ones do not need the folder.

**Back to Gemini's software**
- **Always works:** switch off, take the stick out, switch on.
- **With another stick:** put in a stick that has an empty folder named `MDJ_STOCK`. This is tested on a computer, and not on a
  unit yet.
- **With the buttons:** hold SHIFT and EJECT. After three seconds the screen says `RELEASE`: let go. This is tested on a computer,
  and not on a unit yet.

The last two stop the music, and they last until you switch off. If one of them does not work, use the first way.

To take the player off the unit for good, install Gemini's own update again. The steps are at the end of chapter 0 of the guide
[BRINGUP.md](BRINGUP.md), "Taking the add-on off again". The unit says version 6.10 before and after, so that number does
not tell you whether it worked.

**Two things never to do** while a stick with `MDJ_PLAYER` is in the unit: update the unit's software, or connect a computer
to the USB port on the back. Both can end in an update that the player breaks off halfway, and that can ruin the unit.

**Switch off safely.** Stop the music, then leave the unit alone for ten seconds: the player may still be saving something,
and nothing on the screen tells you so. Make it half a minute with a mix of an hour on the deck, or with a track whose cues
were saved with release A64 or older (see Saving, chapter 2). Then switch off, or pull the stick out. You do not need EJECT.

## 2. The front panel

SHIFT works while you hold it. The small words on the panel are the jobs of the buttons with SHIFT. All buttons in one list:
[buttons.md](buttons.md).

### Load a track

Turn BROWSE to go through the list. Push it to open a row, or to load the track. The new track waits at its first sound. This
is AUTO CUE; SHIFT + KEYLOCK switches it off. Without AUTO CUE a new track starts to play by itself if the deck was empty or
stood on its cue point.

**Careful:**
- If you load a track while the deck plays, the music stops and the new track waits. `load_lock` prevents that (chapter 5).
- At the end of a track the next one of the list starts by itself. `play_mode` switches that off.

### Play and cue

| press | what happens |
|---|---|
| PLAY/PAUSE | Play, pause |
| CUE, while playing | Back to the cue point, and stop |
| CUE, in pause | Puts the cue point here. In VINYL mode you hear the track from here while you hold CUE |
| CUE, on the cue point | Plays while you hold it. Press PLAY as well, and it plays on |

When a track is over and no other one follows, the screen blinks `END`. The deck still counts as playing, as on a CDJ, so
PLAY does nothing. CUE goes back to the cue point, and a hot cue plays from its place. Hold SEARCH back, or turn the wheel
back with your hand on top (VINYL mode), and let go: the music plays on from there by itself.

### The jog wheel

The VINYL button changes the mode. Its light is on in VINYL mode.

| | VINYL mode | CDJ mode |
|---|---|---|
| Hand on top | Stops the music. Turn to scratch. After a backspin the track follows the wheel until it slows down | Nothing special |
| Turn the side | A little faster or slower, as long as you turn | The same, on top too |
| In pause | Silent. Turning moves the track, and you hear it | The last bit of sound repeats, as on a CDJ. Turning moves the point. On the cue point the wheel does nothing until you tap SEARCH |
| START TIME, STOP TIME knobs | How long the music takes to start and to stop. Fully left: at once. Middle: a third of a second. Fully right: over five seconds | Not used |

To nudge a playing track, turn fast enough: slower than half the speed of a playing record does nothing.

### Tempo

| control | what it does |
|---|---|
| Tempo fader | Up is slower, down is faster |
| SHIFT + PITCH BEND − (RANGE) | How far the fader reaches: 6, 10, 16 or 100 %. With 100 %, fully up stops the music, as on a CDJ |
| PITCH BEND −, PITCH BEND + | 4 % slower or faster while you hold it |
| KEYLOCK | Keeps the key of the track. The screen calls it `MASTER TEMPO` |

### Sync

**SYNC** (SHIFT + SEARCH back) makes this deck follow the other unit. **MASTER** (SHIFT + SEARCH forward) makes it give the
tempo. See chapter 4.

### Hot cues

- **HOT CUE 1–4:** an empty one stores the place where you are. A filled one jumps there and plays.
- **SHIFT + HOT CUE** deletes it.
- **Eight hot cues on four buttons:** tap SHIFT by itself, and the buttons play E, F, G and H. Tap again for A to D. The white
  line on the screen shows which four. Every new track starts with A to D.
- While a loop runs, an empty button stores the loop.

![The row of hot cues on the screen, twice: the buttons play A to D, and after a tap on SHIFT E to H](images/manual/screen_hotcues.png)

Above: the buttons play A to D. Below, after a tap on SHIFT: E to H.

**QUANTIZE** (SHIFT + VINYL) puts new cue points, hot cues and loops on the nearest beat. Where rekordbox has found no more
beats, at the very end of a track for example, they stay where you press. It keeps your jumps on the beat too, as on a CDJ:
press a filled hot cue while the music plays, and the music plays on to the next beat. There the hot cue comes in, and the beat
goes on. While it waits, PLAY, CUE, the other hot cues and the loop buttons do nothing. With QUANTIZE off a hot cue comes the
moment you press it.

**Saving.** The player writes new hot cues to your stick by itself, a few seconds later. rekordbox has read such hot cues,
once so far. A CDJ-2000NXS2 finds all eight, and the player keeps what a CDJ has saved: that was tried with the CDJ's own
software on a computer, and not on a real CDJ yet. So work with a copy of your stick. If you want nothing written at all,
put an empty folder named `MDJ_READONLY` on it. New hot cues are then gone when you load the next track.

**If you come from release A64 or an older one:** it saved hot cues D to H, and memory cues, in a way that a CDJ does not
see. Load such a track once, and some seconds later the player has put that right by itself. A CDJ then finds them all. Only
in a track of more than a quarter of an hour do hot cues D to H wait until you store or delete a cue there.

If you have two units, put the new release on both, not on one. When this release has saved memory cues or hot cues D to H of a
track, or put them right, a unit with release A64 or older still shows all cues of that track, but it stores none there any
more: `CUES NOT SAVED: FILE DAMAGED`. Nothing is damaged. The older release only does not know the way in which a CDJ writes them.

### Loops

| control | what it does |
|---|---|
| LOOP IN, then LOOP OUT | The loop starts here, ends here |
| RELOOP/EXIT | Leaves the loop. Again: back into it. With QUANTIZE on, that waits for the beat, like a hot cue |
| AUTO LOOP 2, 4, 8, 16 | A loop of that many beats. While a loop runs, it changes to that length, and its start stays. The same button again leaves it |

With QUANTIZE on, LOOP OUT makes the loop whole beats long, at least one.

A loop that is longer than what is left of the track ends where the track ends and goes round there, as on a CDJ. The screen
still gives the size that you asked for.

**Move the start or the end of a loop while it runs**, as on a CDJ. Press LOOP IN for its start or LOOP OUT for its end. That
light blinks fast, the other one goes dark, and the jog wheel moves that end: 1.8 seconds for a full turn. A tap of SEARCH
moves it one tiny step. The loop plays on. The start goes 0.4 seconds either way at most, the end as far as you like. Press
the same button again when it is right. EXIT, CUE, PLAY/PAUSE, a hot cue and ten seconds without touching the wheel end it
too. For a new loop, leave this one first.

The cue point goes to the start of each loop you make, as on a CDJ. So CUE stops the music there, and PLAY runs in the loop.
Only LOOP ROLL and a loop on a hot cue button leave the cue point where it was.

In pause RELOOP goes to the start of the loop. In VINYL mode it waits there for PLAY, in CDJ mode it plays at once. If the loop
lies far back in the track, RELOOP sometimes comes one beat later: the player has to fetch the music first.

Shorter loops, halving, doubling and LOOP ROLL are on SHIFT (see below). Give a running loop another size, and the music
plays on. If you make it shorter while the part that is cut off is playing, the beat is played out, and then the loop starts
again from its beginning. With QUANTIZE off the music goes back to the beginning of the loop at once, each time you change
the size, as on a CDJ.

### Memory cues

The MDJ-900 has no buttons for them. You do see them: red triangles with their names, and `NEXT CUE` counts down to the next
one. A memory loop that is set to active in rekordbox starts by itself. A spare button can store and call memory cues
(chapter 5). What you store is saved like a hot cue. The player keeps 32 in a track. A CDJ-2000NXS2 shows ten, the ones
stored last.

### Slip

With SLIP on, the track runs on in silence while you scratch, loop, play backwards or hold a hot cue. Let go, and the music is
where it would have been. You can switch SLIP on in the middle of a loop too. A push of the platter, PITCH BEND and the tempo
fader move the silent track as well.

In VINYL mode a pause is a slip too: PLAY brings the music back where it would have been. In a loop, PLAY goes on with the loop
instead, and leaving the loop brings the track back.

CUE and TRACK SEARCH back end the slip, and so does a pause in CDJ mode: the silent track is gone, and the music goes on
from where the deck stands.

The long strip on the screen shows both: the yellow line is the music, the white one the track that runs on. When the track
ends in the meantime, the SLIP light stops blinking and stays on. What you play goes on. Let go then, and the deck stands at
the track's end, as on a CDJ.

On a stopped deck a hot cue is PLAY as well: you hear it for as long as you hold it, and then the track goes on from where it
stood, as if you had pressed PLAY together with the hot cue.

With QUANTIZE on, a hot cue in SLIP starts on the beat and ends on the beat. Hold it until you hear it: a tap that is
over before the beat comes does nothing.

Hold it longer, and the track comes back by itself, as on a CDJ: after four beats of the hot cue, after three in a track below
120 BPM, after two below 90. A hot cue with a loop in it does not loop in SLIP: it plays on past the end of its loop.

REV in SLIP is over by itself after eight beats, as on a CDJ: the light goes out, and the music goes on where it would have been.
Press REV again for eight more. In VINYL mode a hand on the platter ends it too, when you let go.

### Reverse and search

| control | what it does |
|---|---|
| REV | Plays backwards. Again: forwards. With QUANTIZE on, the music turns round on the next beat, both times, so you stay on the beat. Its light goes on and off with the button |
| SEARCH back, forward | Held: through the track at four times the speed. Tapped in pause: one tiny step |
| TRACK SEARCH back | To the start of the track. In its first three seconds: the previous track |
| TRACK SEARCH forward | The next track of the list your track came from |

If a track in the list cannot be played, TRACK SEARCH goes on to the next one that can, and so does the end of a track. The
screen says how many it passed over.

### The browser and the source buttons

| control | what it does |
|---|---|
| BROWSE, turned | Right is down. On the deck screen: opens the list |
| BACK | One level up. Held for a second: the deck screen. On the deck screen: back to the list, where you were |
| USB, LINK | The first page of the stick in this unit, or in the other one (chapter 4) |

### SHIFT with each button

| with SHIFT | on the panel | what it does |
|---|---|---|
| SEARCH back | SYNC | Follow the other deck |
| SEARCH forward | MASTER | Give the tempo |
| TRACK SEARCH back | TIME | Time played, or time left |
| REV | WAVE | Colours of the waveform: RGB or 3-band. If the track has no 3-band one, the screen says so |
| VINYL | QUANTIZE | On, off |
| KEYLOCK | AUTO CUE | On, off, from the next track |
| PITCH BEND − | RANGE | Reach of the tempo fader |
| HOT CUE 1–4 | | Deletes the hot cue |
| LOOP IN, LOOP OUT | /2, X2 | The loop half as long, twice as long |
| RELOOP, held | LOOP ROLL | A loop of 4 beats. Let go, and the music is where it would have been |
| AUTO LOOP 2, 4, 8, 16 | 1/8, 1/4, 1/2, 1 | A loop of 1/8, 1/4, 1/2 or 1 beat |
| BROWSE, turned | | To the next first letter in the list |
| EJECT, three seconds | | Gemini's software (chapter 1) |
| CUE | | Nothing. So CUE cannot stop the music by accident while you hold SHIFT |
| TRACK SEARCH forward, BACK, PITCH BEND +, BPM TAP | TEXT, SEARCH WINDOW, BPM MODE, LOCK | Nothing |
| PLAY, SLIP, USB, LINK, BROWSE pushed | | The same as without SHIFT |

SETTINGS, MIDI, BPM TAP, EJECT and the FILTER knob do nothing by themselves.

### What the lights mean

| light | on | blinking |
|---|---|---|
| PLAY | Playing, or the track is over | Stopped |
| CUE | The same, or stopped on the cue point | Stopped anywhere else: CUE puts a new cue point there |
| HOT CUE 1–4 | This button holds a hot cue | |
| LOOP IN, LOOP OUT | A loop, or its start, is stored | Fast: the jog wheel moves this end of the loop. The other light is dark |
| AUTO LOOP | This loop runs, also the short one with SHIFT | |
| SLIP | Slip is on | The track runs on in silence behind what you hear, and has not ended yet |
| KEYLOCK, VINYL, REV | It is on | |
| USB, LINK | You browse this stick, or the loaded track comes from it. Both can be on | |
| Ring in the jog wheel | One dot, once round in 1.8 seconds of music | |
| Two VINYL lights in the jog wheel | VINYL mode | Just after a big jump. A long backspin can fall silent until they stop |

PLAY and CUE do as on a CDJ. Without a track on the deck only USB or LINK is on. RELOOP, SYNC and MASTER have no light: look at
the screen.

## 3. The screen

### The deck

![The deck screen, with the numbers of the table](images/manual/screen_deck.png)

| | where | what you see |
|---|---|---|
| 1 | top left | Cover, title, artist |
| 2 | top, the box | The number of this player, when the LINK cable is in. Red: a DJM mixer has this channel open |
| 3 | top right | The tempo you hear, in BPM. Orange: KEYLOCK is on |
| 4 | under it | Key, and how far the tempo is from the original. Orange: SYNC is on |
| 5, 7 | above and under the close-up | The part of the track, as rekordbox found it: intro, verse, up, down, bridge, chorus, outro |
| 6 | the big picture | Close-up. The red line in the middle is now. White lines: the first beat of a bar. Letters: hot cues. Red triangles: memory cues. Orange: the loop |
| 8 | the long strip | The whole track. The white line is now. What you played is darker. With SLIP on, as here, the yellow line is now, and the white one is the track that runs on |
| 9 | bottom left | Messages, in yellow, for two and a half seconds. Otherwise the other unit: `LINK` means it is there (not shown while SYNC or MASTER is on), `FROM` means this track is on its stick |
| 10 | under it | Bars and beats to the next memory cue |
| 11 | the big clock | Time played, or time left. Flashes red in the last 30 seconds |
| 12 | bottom right | `PLAY`, `PAUSE`, or `END` when the track is over, and what is on. `SLIP` is red while the music is away, as here. `RELOOP`: a loop is stored. For `SYNC` see chapter 4 |
| 13 | under it | The hot cues, in their rekordbox colours. Two bars: a loop. White line: the four your buttons play |
| 14 | under that | The beat of the bar |

### A track without rekordbox's analysis

![The deck with a track that rekordbox has not analysed](images/manual/screen_plain.png)

The screen says `NO REKORDBOX ANALYSIS`. The track plays, but there are no beats, no waveform and no BPM. The bar is the whole
track: what you played is dark, the white line is now, and the marks above it are minutes.
- QUANTIZE and SYNC do nothing. The tempo fader works, also while SYNC is on.
- A loop is as long as it would be at 128 BPM.
- New hot cues are not saved.

If the screen says `NO WAVEFORM`, only a part of the analysis is missing. In both cases: analyse the track in rekordbox and
export it again.

### The browser

![The browser](images/manual/screen_browser.png)

On top: which list this is, how it is sorted, and your row out of how many. Below: title, artist, key (as rekordbox wrote it)
and BPM. Your row is blue and shows its cover. A letter with an accent stands with its plain letter; Greek and Cyrillic names
come after the Z.

The first page of a stick has two rows: `TRACK` (all tracks) and `PLAYLIST`. BACK on that page shows what is on the stick and,
for your own stick, how much room is left. BACK once more is the deck.

A folder of playlists has a `[+]`. Push BROWSE to go in, and BACK to come out again.

![A list of playlists, with a folder](images/manual/screen_folders.png)

### Messages

In the browser a message stands over the top line.

| on the screen | what it means | what to do |
|---|---|---|
| `Insert a rekordbox USB stick`, `INSERT A USB STICK` | No stick, or one the player cannot read | Chapter 6 |
| `NO REKORDBOX LIBRARY ON THE STICK`, `LIBRARY FILE DAMAGED: …` | rekordbox's list of your music is missing or broken. `PARTS MISSING`: what is left of it works | Export to the stick again |
| `LIBRARY: ONLY … OF …`, `LIBRARY: SOME …` | There is more on the stick than the player can hold (chapter 1) | Put less on the stick |
| `AAC NOT SUPPORTED`, `SAMPLE RATE NOT SUPPORTED` | This file cannot play. Your old track stays | Make it an MP3, WAV, AIFF or FLAC, up to 192 kHz |
| `CANNOT LOAD THIS TRACK` | The file is missing, damaged or over 2 GB. Your old track stays, but after a damaged MP3 **the deck is empty** | Export the track again |
| `… TRACKS SKIPPED: CANNOT BE PLAYED` | TRACK SEARCH, or the end of a track, passed over that many | |
| `NO MORE TRACKS THAT CAN BE PLAYED` | Nothing further on in the list plays | Pick a track |
| `50 TRACKS IN A ROW CANNOT BE PLAYED` | The player stopped looking | Press TRACK SEARCH again: it goes on from there |
| `USB: THE TRACKS CANNOT BE READ` | The stick has bad places | Use another stick |
| `CANNOT LOAD: OUT OF MEMORY` | No room for this track. The deck is empty | Load it again. If that fails, switch off and on |
| `ANALYSIS TOO BIG: …` | The track plays without its waveform, or without its beats | Is it over five hours long? If not, analyse it again |
| `LOAD LOCK: PAUSE FIRST` | The deck plays and is locked | Pause, then load |
| `NO SOUND: OUTPUT FAILED, TRYING AGAIN` | The unit's sound output failed. The player opens it again every second | Wait for `SOUND IS BACK`. If it does not come, switch off and on |
| `USB REMOVED`, `NO USB` | The stick is out. The track plays on for 40 seconds at most; a loop that runs goes on | Put it back. `USB REMOVED: PAUSED`: put it back and press PLAY |
| `CUES NOT SAVED: …` | Your hot cues work now, but are not on the stick. `WRITE-BACK OFF`: the stick has `MDJ_READONLY`, or the settings file is not plain text. `LINK TRACK`: it is the other unit's stick. `NO ANLZ FILE`: rekordbox did not analyse the track. `FILE DAMAGED`, `LIST TOO BIG`: the analysis is damaged, or has more than 32 memory cues. `USB REMOVED`: the stick was out as you loaded the next track | Set them in rekordbox |
| `USB READ-ONLY: …`, `USB WRITE ERROR: …`, `OTHER USB: …` | The stick refuses to be written, or is another one | Check the stick on a computer |
| `USB SLOW: NOT SAVED YET` | For 20 seconds the stick has not finished what was to be saved: a hot cue, or a setting | Leave it in. If this comes often, use another stick |
| `SAVING TO USB, THEN LOADING` | The changes of two tracks are still being saved. The next track loads by itself behind that | Wait a few seconds |
| `MY SETTINGS LOADED` | rekordbox's settings were taken over (chapter 5) | |
| `NO 3-BAND WAVEFORM ON THIS TRACK` | WAVE counts for the next tracks that have one | |
| `NO PLAYER ON THE LINK PORT`, `SYNC: NO PLAYER ON THE LINK`, `MASTER: NO PLAYER NUMBER YET` | No other unit heard, or no network | Check the cable. Does the other unit run this player? Wait ten seconds and press it once more. Still nothing: chapter 6 |
| `MASTER OFF: PLAYER NUMBER LOST` | Another player with the same number has come onto the network. This one plays on under the next free number, and is MASTER no more | Press MASTER to have it back |
| `SYNC ON (THIS DECK IS MASTER)` | This deck gives the tempo. It follows only once MASTER is on the other deck | |
| `SYNC OFF: FADER TAKES OVER AT …` | The tempo stays as it is | Move the fader to that place. Then it works again |
| `SYNC NEEDS REKORDBOX'S ANALYSIS` | SYNC is on, but this track has no beats to go by. It plays at the tempo of your fader | Analyse it in rekordbox. The next track is in SYNC again |
| `… ASKING …`, `MASTER (HANDOVER)`, `MASTER: HANDING OVER`, `MASTER MOVED…` | MASTER goes to this deck, or to the other | |
| `LINK: NO LIBRARY…`, `LIBRARY TOO BIG`, `BAD LIBRARY`, `FETCH FAILED`, `DOES NOT ANSWER`, `CANNOT START` | The other unit's list cannot be read. Too big: over about 5,000 tracks | Press LINK again. If that fails, export that stick again |
| `LINK: NO MEMORY FOR ITS LIBRARY` | Your own track leaves no room for the other unit's list | Load a shorter track, then press LINK again |
| `LINK: PLAYER SILENT…`, `LINK: READ FAILED…`, `LINK LOST` | The other unit stopped answering | Chapter 6 |
| `KEEP HOLDING…`, `RELEASE…`, `STARTING STOCK FIRMWARE` | On the way to Gemini's software | Let go at `RELEASE` |

Other messages, such as `HOT CUES E-H` or `USB READY`, only say what just happened.

## 4. Two units together

**Connect** the LINK ports of both units with network cables to your home network, or to a small network switch (the box that
joins such cables). Both units must run this player; put the same release on both. They find each other by themselves. So far
that was tried only on a home network and with both units set up for testing, not with sticks made as this manual says. A
switch by itself, or one cable straight from unit to unit, should work too, but nobody has tried it.

**Play from the other stick.** Press LINK, and browse and load as always. Leave the other unit on, with its stick in. The
second unit then needs only a stick with the folder `MDJ_PLAYER` to start. Everyone on that network can read your stick too;
`link_share` stops that (chapter 5).

**SYNC.** Press SYNC on the deck that has to follow. The other deck becomes MASTER by itself. Your deck takes the master's tempo
at once, also where your fader does not reach, and shows the master's BPM. If your deck plays already, it jumps to the nearest
beat: half a beat at most, and you hear a short skip.

| with SYNC on, you | the deck |
|---|---|
| press PLAY | Comes in on the beat, wherever you start: it waits for the beat, half a beat at most, or starts at once, a little further on. You never hear music from before the place where it stood. While it waits, the light of PLAY is on; press PLAY again, and it stays where it is |
| press a hot cue in pause, or let go of SEARCH while it plays | Does the same, from there |
| press TRACK SEARCH, or let the next track start by itself | Waits for the beat, one beat at most. So you hear the track from its very first sound |
| hold the platter, scratch, play backwards, or run a loop that is off the beat | Goes along with you. As soon as you let go, or leave the loop, it is on the beat again |
| nudge, or use PITCH BEND | Keeps the tempo and lets the beat be, so your nudge stays. The screen says `BPM SYNC`. From then on you keep the beat yourself, at PLAY and on the next track too. Press SYNC twice, off and on, and the deck is on the beat again |
| press a hot cue or RELOOP while it plays | With QUANTIZE on: comes in on the beat. With QUANTIZE off: comes at once, and if that is off the beat, it stays so, as after a nudge |
| move the tempo fader | Does nothing with it |
| press SYNC again | Is free again. The tempo stays until you move the fader to it. If the fader does not reach that far, move it to its end |

| on the screen | what it means |
|---|---|
| `SYNC`, steady | On the beat |
| `SYNC`, blinking | Not on the beat. Your deck is on its way there or stands still, a loop runs off the beat, or there is nothing to follow: no other unit, or a track there that rekordbox has not analysed |
| `SYNC`, grey | rekordbox has not analysed your track. It plays at the tempo of your fader. The next track is in SYNC again |
| `SYNC`, blinking red | The master is twice as fast as your track, or more: 174 BPM against 87, for example. Your deck plays at twice its own tempo, off the beat |
| `BPM SYNC` | Only the tempo follows the master. The beat is where you have put it |

- When the beat of the master jumps, after a hot cue off the beat for example, your deck goes after it. It runs faster or slower
  for two seconds, and you hear that.
- When the master stops or loads a new track, MASTER goes to the other deck if that one plays in sync. MASTER, pressed on the
  deck that has it, gives it up. If SYNC is on there, that deck then follows the other one, as if you had just pressed SYNC.

**What to expect today.** On two MDJ-900s, in December 2026, the beats stayed together to about a thousandth of a second. That is
what the players themselves measured; nobody has recorded the sound of both yet. While you move the tempo fader of the master, the
other deck can be up to 15 thousandths behind.

**With CDJs and DJM mixers** SYNC and MASTER are meant to work too, over a network switch or the mixer's LINK ports, but without a
router: a CDJ that has its address from a router does not hear this player yet. Nobody has tried it with real ones.

## 5. Settings

Two places hold them:

1. **My Settings in rekordbox.** They go to the stick with your export. The player takes them over by itself, once. After that
   your buttons count, at the next start too, until you export other My Settings. Is your waveform blue? Press WAVE, or change
   WAVEFORM COLOR there. Are all your hot cues green? Change HOT CUE COLOR there.
2. **The file `MDJ/mdj_settings.txt` on the stick.** The player makes it by itself. One setting on each line. Change it on a
   computer and keep it plain text. Leave the line `rb_taken` as it is: by it the player knows your My Settings.

What you set with KEYLOCK, VINYL, QUANTIZE, RANGE, TIME, WAVE and AUTO CUE goes into the file and comes back at the next start
(not with `MDJ_READONLY` on the stick).

| in the file | what it does | normal | in My Settings |
|---|---|---|---|
| `load_lock` | 1: no loading while the deck plays | 0 | EJECT/LOAD LOCK |
| `play_mode` | 0: the next track starts by itself. 1: stop at the end | 0 | PLAY MODE |
| `auto_cue_level` | Where a new track waits. 0 to 7: the first sound, from loud (−36 dB) to very soft (−78 dB). 8: the first memory cue | 7 | AUTO CUE LEVEL |
| `quantize_beat` | QUANTIZE on 0: whole beats, 1: 1/2, 2: 1/4, 3: 1/8. With 1 to 3 a hot cue comes sooner, but the beat can shift by such a part | 0 | QUANTIZE BEAT VALUE |
| `wave` | Waveform. 0: RGB, 1: 3-band, 2: blue | 0 | WAVEFORM COLOR |
| `key_alnum` | The key on the deck. 0: Am, 1: 8A | 0 | KEY DISPLAY FORMAT |
| `zoom` | The close-up shows 0: 8, 1: 6, 2: 4, 3: 3.2 seconds | 1 | |
| `browse_sort` | All tracks in the order of 0: title, 1: artist, 2: BPM, 3: key | 0 | |
| `hotcue_bank` | 0: a tap on SHIFT does nothing, only hot cues A to D | 1 | |
| `autoloop` | LOOP ROLL. 2: one beat, 3: two, 4: four, 5: eight | 4 | |
| `cue_write` | 0: never write hot cues to the stick | 1 | |
| `link_share` | 0: nobody can read your stick over the network, the other unit neither | 1 | |
| `rb_settings` | 0: never take over My Settings | 1 | |

**Spare buttons.** SETTINGS, MIDI and BPM TAP can get a job. Put a plain text file named `MDJ_KEYMAP.txt` on the stick, next to
`PIONEER`, with one line for each job. What stands after the number is only a note:

```
ZOOM=B1:1580                  SETTINGS: zoom the waveform
SORT=B1:2087                  MIDI: sort the list by title, artist, BPM or key
CALL_NEXT=B1:2587             BPM TAP: go to the next memory cue
CALL_PREV=SHIFT+B1:2587       SHIFT + BPM TAP: go to the previous one
MEMORY=SHIFT+B1:1580          SHIFT + SETTINGS: store the cue point as a memory cue
```

Other jobs go the same way. `BEAT_JUMP_BACK` and `BEAT_JUMP_FWD` jump four beats (BEAT JUMP BEAT VALUE in My Settings
changes that). `KEY_DOWN` and `KEY_UP` move the key by a semitone. `KEY_SYNC` is a switch: on, the key goes to the nearest
one that fits the master's. `DELETE` deletes the memory cue where you are.

All these jobs are tested on a computer, and not on a unit yet.

## 6. When something goes wrong

Find what you see, and try what stands there in order. If nothing helps: switch off, take the stick out, switch on, and you
have Gemini's software.

**Gemini's software starts.** Is the player on this unit at all (chapter 1)? Was the stick in before you switched on? Is the
folder named `MDJ_PLAYER`, and not inside another folder? A slow stick sometimes comes too late: switch off and on once more.

**The stick is not read.** Is it FAT32? Large sticks often come as exFAT. Does it have the folders `PIONEER` and `Contents`?
Export it again from rekordbox, or try another stick.

**A track does not load.** Read the message (chapter 3). Is it an .m4a file? Is `load_lock` on? Else export the track again.

**No sound.** Does the time run? Then check the cable and the channel on your mixer; the MDJ-900 has no headphone socket. Is
`SLIP` red with `PAUSE` next to it? Press PLAY. Load another track. Then switch off and on.

**A FLAC goes silent** for a moment, or for good. The file is damaged there. Export the track again.

**The tempo fader does nothing.** SYNC is on, or was on. Switch it off and move the fader to the tempo you hear, or to its end
if it does not reach that far.

**A hot cue or PLAY comes late.** With QUANTIZE on, a hot cue waits for the beat. With SYNC on, PLAY does. On a CDJ it is the
same. Switch them off, and the music comes the moment you press.

**SYNC is on, but the beats are apart.** Does the screen say `BPM SYNC`? Then you have moved the beat yourself, with a nudge for
example, and only the tempo has followed since. Press SYNC twice: off, and on.

**My hot cues are gone.** Did you tap SHIFT? Tap it again. New ones are not saved with `MDJ_READONLY` on the stick, on a
track from the other unit's stick, or on one that rekordbox has not analysed.

**The units do not find each other.** Check the cables. Then switch one of the two off and on again. Each unit makes up a
network address of its own when it starts, and it can happen that both make up the same one. Then neither hears the other.
That is a fault of this release.

**LINK LOST.** The other unit has not answered for ten seconds. A track from its stick plays on for 40 seconds at most: start
one from your own stick (press USB). Check the other unit and the cable. When it is back, its list comes back by itself.

**The screen is frozen.** Wait a minute: the unit notices, and starts the player again with an empty deck. If the player keeps
failing, Gemini's software takes over. If nothing happens, switch off and on.

## 7. What differs from a CDJ

Where this manual says "as on a CDJ", it means a CDJ-2000NXS2: this player was compared with that model's own software, run on
a computer, not with a real one. Other CDJs may do some things differently.

- An AUTO LOOP button leaves its loop when you press it again. On a CDJ only RELOOP/EXIT does.
- There are no buttons for memory cues, beat jump, key sync or zoom. A spare button can get such a job (chapter 5).
- When a track ends behind SLIP and the next one is to follow, a CDJ lets the slip run on into that one. This player starts the
  next track from its beginning as soon as you let go.
- In SLIP with QUANTIZE on, a hot cue that you let go right on a beat sounds for a few hundredths of a second only, and the music is
  back where it would have been. A CDJ plays the whole beat there, or nothing.
- When the stick is pulled, a CDJ keeps a short loop going by itself. This player stops when its 40 seconds are over, unless
  you have set a loop.
- A CDJ finds the beats of a track that rekordbox has not analysed. This player does not.
- The browser has all tracks and the playlists only: no search, artists, albums or history. Names in other letters than Latin,
  Greek and Cyrillic, such as Japanese, show as question marks.

**Not possible yet:** AAC and Apple Lossless files, exFAT sticks, sticks with only the newer OneLibrary on them (djay Pro
and Traktor make such ones), playing from a CDJ's stick or the other way round, and using the unit as a controller for a
computer.

## 8. The other units

The same software fits the MDJ-500, MDJ-600 and MDJ-1000, but **nobody has tried the player on one of them.** What is known:

| | MDJ-500, MDJ-600 | MDJ-1000 |
|---|---|---|
| Buttons the player should know | HOT CUE 1–4, VINYL, KEYLOCK, SLIP, turning BROWSE | The same, and LOOP IN, LOOP OUT, RELOOP |
| LINK port | None: no second unit, no SYNC | Yes |
| CD drive | On the MDJ-600. The player does not play CDs | The same |

PLAY, CUE, BACK and pushing BROWSE do nothing until somebody has measured them, so you cannot even load a track. Whether the
lights, the jog wheel, the knobs and the screen behave, nobody knows.

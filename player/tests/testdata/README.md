Synthetic test audio (no copyrighted material): 12 s, 128 BPM kick/hat/pad pattern, 192 kbps.
- `synth_caseA.mp3` — plain stream, no Xing/Info tag (case A), 461 frames.
- `synth_caseD_lame.mp3` — same audio with a hand-built Info + LAME tag (valid CRC, enc_delay 576):
  case D; its control frame decodes as 26.12 ms of silence in a raw decode.
- `synth_caseD.DAT/.EXT` — a fake "rekordbox" analysis of the gapless decode of the case-D file
  (PQTZ beats at the kick times, PWV5 heights 150/s); rekordbox's t=0 sits 51.2 ms into the raw decode
  (control frame + 1105 samples): the time axis the player's `mdj_mp3.h` reproduces (`tests/axis_test.c` checks it on real files).
Generated with lameenc + numpy (see FINDINGS Addendum 21/23).
- `sim_*.txt` — the sim scripts verify.sh runs (`mdj_player --sim`); `mysetting/` — rekordcrate's reference
  My Settings export (`PIONEER/*.DAT`), and `fields.txt`, what release A64 took each value of each of its bytes for; `synth_src*.{wav,flac,aiff}` — the lossless-reader fixtures.
- `settings/` — settings' files as release A64 wrote them (`tests/settings_test.c`).
- `screens.txt` — the screens of the picture book, their moments and captions (`tests/screens.py`).

/* mdj_player.c — the replacement player for the Gemini MDJ (cdmpnext / i.MX23).
 *
 *   library (export.pdb) -> browse -> load track:  MP3 (libmad) -> PCM window -> deck -> ALSA
 *                                                  ANLZ .DAT/.EXT -> grid, waveform, cues
 *   /dev/keyb -> keymap -> deck actions ; screens on /dev/fb0 (and the panel driver's second buffer: mdj_fb.h) ; LEDs/ring via /dev/keyb,/dev/vfd
 *
 * Threads: audio (deck render -> ALSA: ONE period under the deck mutex, then a blocking write; audio_period x audio_periods
 *          from the settings, rewind on jumps and self-tuning per Addendum 51), decoder (mdj_pcm_fill_step loop),
 *          main (input poll ~500 Hz, UI ~25 fps from a snapshot of the deck, LEDs).
 * Contract with mdj_checker.sh (FINDINGS Addendum 42 — the player must always be able to give the unit back):
 *   exit 42  hand over to the stock app (and its SHIFT+USB updater) for this boot. Triggers, none of which depend on
 *            the button map, the screen or the audio working: SHIFT+EJECT held 3 s and then let go (the driver's own
 *            GPIO fields, active-low; mdj_hatch.h), or a file/folder named MDJ_STOCK* (any case, any extension) on any
 *            partition of any stick the player mounts (mdj_stick.h).
 *   MDJ_HANDOVER=<file> (environment): written with the reason FIRST on a hand-over, so the checker starts the stock
 *            app even when the rest of the shutdown crashes or is killed — it trusts the file, not just the exit code.
 *   exit 43  this hardware cannot be driven (no framebuffer, /dev/keyb or audio): the checker skips straight to the next
 *            candidate (stock for the baked player) instead of crash-looping. /dev/keyb is opened ONCE (O_RDWR): every
 *            cdmp_drv device is single-open, a second open gets EBUSY (mdj_output.h).
 *   exit 0   clean stop (SIGTERM/SIGINT, e.g. mdj_net.py restart): cues and settings saved, the stick unmounted.
 *   MDJ_HEARTBEAT=<file> (environment): the main loop re-creates that file every second; the checker kills a player
 *            whose heartbeat stops for a minute. A player that never creates it is never watched (old builds).
 *   --ping   prints "mdj_player ping ok" and exits 0 before touching anything (the checker's sanity check on overrides).
 *
 * Device:  mdj_player [--stick /tmp/0] [--keyb /dev/keyb] [--vfd /dev/vfd] [--fb /dev/fb0] [--tty0 /dev/tty0] [--pcm /dev/snd/pcmC1D0p] [--pcm2 /dev/snd/pcmC0D0p|none]
 *                     [--audio PERIOD:PERIODS[:REWIND]]  (this run's output geometry instead of the stick's settings; self-tuning off)
 *           (without --pcm the DAC card is picked from /proc/asound/cards, the other card is mirrored: mdj_audio.h)
 * Host sim: mdj_player --sim OUT.raw SCRIPT.txt [--shots DIR] --track file.mp3 ANLZ.DAT ANLZ.EXT
 *           SCRIPT lines: "<ms> <EVENT> [arg]" — PLAY | CUE_DOWN | CUE_UP | HOT n | HOT_UP n |
 *           LOOP n | LOOP_EXIT | SLIP 0/1 | QUANT 0/1 | MT 0/1 | PITCH pct | JOG delta touched |
 *           TOUCH 0/1 | CALL -1/1 | ZOOM | WAVE | MEM | MEMDEL | SAVE | SHOT name.ppm | LOAD track_id | USB 0/1 | BANK | RAM label | END
 *           (HOT n = the n-th PHYSICAL button (0-3 on every MDJ) through the hot cue bank; BANK flips A-D <-> E-H like a bare SHIFT tap;
 *            BUTTONS shift eject ms drives the real SHIFT/EJECT logic — a tap of SHIFT alone also flips the bank; LADDER bank adc ms [shift]
 *            a ladder button through the real decode, held on while ms < 0, SHIFT held with shift 1; DELTAS rotary jog one record's
 *            BROWSE and jog turns; FRAMES logs the frames presented since the last FRAMES, with MDJ_SIM_FPS=n a frame every 1000/n ms
 *            of the sim's time drawn and presented through mdj_fb_flip to a model of fb0; LEDS logs the LEDs the state asks for;
 *            since test player 6b PUSH dps ms [touched] the jog turned at dps degrees a second (signed) for ms, read every 1 ms through
 *            the real decode and the reader's step as the rendering goes on, its count the driver's every 6 ms, and 150 ms of reads after
 *            it; since test player 6f URGENCY text and URGENCYGONE the urgency rule's file beside the shots, then the main loop's look,
 *            and FRAMEREC 1/0 the per-frame record's flag, its frames those MDJ_SIM_FPS draws, its file beside the shots)
 *           (LOAD needs --stick DIR laid out like the USB stick: PIONEER/rekordbox/export.pdb, Contents/, PIONEER/USBANLZ, PIONEER/Artwork)
 *           (--save-cues lets the sim write cue changes back into the given .DAT/.EXT, like the device does)
 *           (--mlock: mlockall(MCL_CURRENT|MCL_FUTURE) after the arguments, as the device does after its threads start, so RAM
 *            reports what the box would pin; RAM label prints rss / peak / locked from /proc/self/status — Addendum 54)
 * Cue write-back: hot cues / memory cues set on the box are written into the track's ANLZ files
 * (mdj_anlz_write.h) ~1.5 s after the last change and on unload — the stick is remounted rw just
 * for the write. Disabled by cue_write=0 in the settings or an MDJ_READONLY* entry in the stick root (any case or extension).
 * All audio processing integer; libmad FPM_ARM; no soft-float in any hot path. */
#define _GNU_SOURCE 1                  /* fopencookie for the LINK file client (mdj_link.h); syscall (mdj_plnet.h) */
#define MDJ_PCM_DEBUG
static void app_au_say(const char*fmt,...) __attribute__((format(printf,1,2)));   /* (with the audio thread, below): the device guard's line,
                                                                                  * when the audio thread opens a PCM it refuses, goes to the main loop */
#define MDJ_DEVGUARD_SAY(...) app_au_say(__VA_ARGS__)
/* the per-frame record (mdj_framerec.h, test player 6f; DECISIONS Q200, Q203): while it runs (g_fr_on, the main loop's), the decoder's reads of
 * the stick are timed (the source's MDJ_SRC_IO, into g_src_io_us: the decoding thread's alone) and the frame's two checkpoints inside the
 * deck screen taken (mdj_ui.h's MDJ_UI_MARK); not running, one load of a word each */
#include <stdint.h>
static volatile int g_fr_on; static uint32_t g_src_io_us; static int64_t g_ui_mark[2];
static int64_t now_us(void);
#define MDJ_SRC_IO(stmt) do{ int64_t t_io=__atomic_load_n(&g_fr_on,__ATOMIC_RELAXED)?now_us():0; stmt; if(t_io) g_src_io_us+=(uint32_t)(now_us()-t_io); }while(0)
#define MDJ_UI_MARK(k) do{ if(__atomic_load_n(&g_fr_on,__ATOMIC_RELAXED)) g_ui_mark[(k)]=now_us(); }while(0)
#include "mdj_pcm.h"
#include "mdj_deck.h"
#include "mdj_anlz.h"
#include "mdj_wave.h"
#include "mdj_cues.h"
#include "mdj_anlz_write.h"
#include "mdj_library.h"
#include "mdj_ui.h"
#include "mdj_keymap.h"
#include "mdj_input.h"
#include "mdj_output.h"
#include "mdj_jog.h"
#include "mdj_settings.h"
#include "mdj_mysetting.h"
#include "mdj_diag.h"
#include "mdj_keyname.h"
#include "mdj_hatch.h"
#include "mdj_stick.h"
#include "mdj_sync.h"
#include "mdj_link.h"
#include "mdj_plnet.h"
#include "mdj_outclock.h"
#include "mdj_thread.h"
#include "mdj_decprio.h"
#include "mdj_rotary.h"
#include "mdj_reader.h"
#include "mdj_jogrec.h"
#include "mdj_framerec.h"
#include "mdj_knob.h"
#include "mdj_aulog.h"
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mount.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sched.h>
#include <signal.h>
#include <dirent.h>
#include <strings.h>
#include <errno.h>
#include <stdarg.h>

/* the lines said with the deck lock held (test player 6g; Sander's decision of 2026-12-01, DECISIONS Q199's second item; release A59's second check,
 * its low: FINDINGS Addendum 82 §23). The audio thread (SCHED_FIFO) takes the deck lock every period, and musl's stdio lock has no priority
 * inheritance: the main loop inside a print with the deck lock held, waiting for stderr's lock while another thread printed (a toast, a sync or Pro
 * DJ Link role, MASTER TEMPO, the hot cue bank, ...), made the audio thread wait for that thread (an xrun at worst). As the audio thread's own
 * lines since A59 (mdj_aulog.h), this file's lines to stderr made while their thread holds the deck lock now go into a buffer (vsnprintf: no lock,
 * no allocation, no system call) and out to stderr in their order once the lock is let go (app_mx_unlock, on the same thread: copied while it
 * still holds the lock, app_mx_unlock_say); any other line as before. Below, every pthread_mutex_lock, _trylock and _unlock of this file (all of them the deck lock's) goes through app_mx_lock, app_mx_trylock
 * and app_mx_unlock, which keep the holder, and every fprintf through app_fprintf. The audio thread prints nothing under the lock (its lines: app_au_say), so its unlock
 * writes nothing; the 1 ms reader takes the lock with its own trylock (mdj_reader.h, included above) and never prints at all: since 6g's fix round (its independent
 * check's L6) a line its thread says through app_fprintf is not printed, only counted (g_rdt_unsaid: no stdio, no system call on that SCHED_FIFO thread), and the main
 * loop says how many (app_rd_say); tests/rdmain_test.c [7] counts every stdio call on the reader's thread, its step and the keys it acts on with their callees */
static char g_ml_buf[8192]; static uint32_t g_ml_n, g_ml_lost; static int g_ml_held; static pthread_t g_ml_owner;
static pthread_t g_rdt; static int g_rdt_set; static uint32_t g_rdt_unsaid;     /* the reader's thread, named by itself (app_reader); its lines not printed (one writer: it) */
static int app_mx_lock(pthread_mutex_t*m){ int r=pthread_mutex_lock(m); if(!r&&!g_ml_held++) __atomic_store_n(&g_ml_owner,pthread_self(),__ATOMIC_RELAXED); return r; }
static int app_mx_trylock(pthread_mutex_t*m){ int r=pthread_mutex_trylock(m); if(!r&&!g_ml_held++) __atomic_store_n(&g_ml_owner,pthread_self(),__ATOMIC_RELAXED); return r; }
__attribute__((noinline)) static int app_mx_unlock_say(pthread_mutex_t*m){   /* (the holder's lines: copied while it still holds the lock, so the next holder's
                                                                                    * cannot overwrite them, and written once it is let go) */
  char b[sizeof g_ml_buf]; uint32_t n=g_ml_n, lost=g_ml_lost; memcpy(b,g_ml_buf,n); g_ml_n=0; g_ml_lost=0; g_ml_held=0; __atomic_store_n(&g_ml_owner,(pthread_t)0,__ATOMIC_RELAXED);
  int r=pthread_mutex_unlock(m);
  if(n) fwrite(b,1,n,stderr); if(lost) fprintf(stderr,"log: %u line(s) said under the deck lock dropped (its buffer full)\n",lost);
  return r; }
static int app_mx_unlock(pthread_mutex_t*m){
  if(g_ml_held==1&&(g_ml_n||g_ml_lost)) return app_mx_unlock_say(m);
  if(!--g_ml_held) __atomic_store_n(&g_ml_owner,(pthread_t)0,__ATOMIC_RELAXED);
  return pthread_mutex_unlock(m); }
__attribute__((format(printf,2,3))) static int app_fprintf(FILE*f,const char*fmt,...){
  if(__atomic_load_n(&g_rdt_set,__ATOMIC_ACQUIRE)&&pthread_equal(pthread_self(),g_rdt)){ __atomic_store_n(&g_rdt_unsaid,__atomic_load_n(&g_rdt_unsaid,__ATOMIC_RELAXED)+1,__ATOMIC_RELAXED); return 0; }   /* (the
                                                                                    * 1 ms reader's thread: not printed, counted) */
  va_list ap; va_start(ap,fmt); int r;
  if(f==stderr&&pthread_equal(__atomic_load_n(&g_ml_owner,__ATOMIC_RELAXED),pthread_self())){ uint32_t room=(uint32_t)sizeof g_ml_buf-g_ml_n; r=vsnprintf(g_ml_buf+g_ml_n,room,fmt,ap);
    if(r>=0&&(uint32_t)r<room) g_ml_n+=(uint32_t)r; else { g_ml_buf[g_ml_n]=0; g_ml_lost++; } }
  else r=vfprintf(f,fmt,ap);
  va_end(ap); return r; }
#undef pthread_mutex_lock
#undef pthread_mutex_trylock
#undef pthread_mutex_unlock
#undef fprintf
#define pthread_mutex_lock(m) app_mx_lock(m)
#define pthread_mutex_trylock(m) app_mx_trylock(m)
#define pthread_mutex_unlock(m) app_mx_unlock(m)
#define fprintf(...) app_fprintf(__VA_ARGS__)

#define PERIOD 512
/* (the device output geometry is audio_period x audio_periods from the settings, Addendum 51; PERIOD is the sim render chunk) */
#define WINDOW_S 60
#define BEHIND_S 20
enum { SCREEN_DECK=0, SCREEN_BROWSE=1 };
static const int PITCH_RANGES[]={6,10,16,100};
static const int BEATJUMP_BEATS[8]={1,1,2,4,8,16,32,64};                      /* My Settings BEAT JUMP index (1/2 beat is not supported: 1) */

typedef struct {
  /* library + browser */
  mdj_lib_t lib; int have_lib; mdj_browse_t br; char stick[256];
  /* loaded track */
  mdj_src_t mp3; mdj_pcm_t win; int have_track; mdj_grid_t grid; mdj_wave_t wave; mdj_cues_t cues; mdj_ui_meta_t meta; uint32_t total;
  uint32_t rate;
  /* cue write-back: the ANLZ paths of the loaded track, the deck's cue generation last written / last seen */
  mdj_anlz_file_t anlz[2]; uint32_t saved_gen, seen_gen; int64_t cue_change_us; int cue_write; int cue_saves, cue_save_errors, cue_fail;   /* the DAT and the EXT: paths, fingerprints (mdj_anlz_write.h) */
  int cue_lossy, cue_damaged, cue_other, cue_unload; int sim_save_cues; uint32_t wb_off_gen;   /* wb_off_gen: the load whose "WRITE-BACK OFF" toast was shown (S27) */   /* entries a write-back would delete or change (Addendum 58); of them, what a file as rekordbox writes it does not hold (its own toast: review F15); OTHER USB seen; the write at an unload (not retried) */
  /* deck */
  mdj_deck_t*deck; pthread_mutex_t mx;
  /* settings */
  mdj_settings_t set; int zoom_i, elapsed, range_i, trim_mode; int32_t pitch_q16; int64_t t0_us;
  /* ui */
  int screen; mdj_fb_t fb; int have_fb; mdj_out_t out; int have_out; mdj_keymap_t km;
  int fb_rot_on, fb_two; int64_t fb_log_us; uint32_t fb_flips0, fb_idle0, fb_whole0; uint64_t fb_sum0, fb_rows0, fb_spans0, fb_idleus0, fb_wholeus0;   /* the screen's way round is decided (the unit type known); the copy's counters at its last log line */
  int64_t fb_t0_us, fb_iv0_us;                                                    /* two buffers: when they began, and the last log line (the flips a minute) */
  mdj_jog_t jog; int unit_type, npads; int64_t last_jog_us;    /* unit type (ioctl) -> jog center display kind (mdj_jog.h) and hot cue pad count */
  int km_unit;                                                  /* the unit type's keymap and LED map applied (main, after the first mount): a later mount
                                                                 * builds the maps again, the stick's file between the defaults and the unit's (app_mount_stick) */
  /* hot cue bank (Addendum 51): which four cues the four HOT CUE buttons drive; a bare SHIFT tap (pressed and released
   * within 600 ms with nothing else used meanwhile) flips it. shift_used: something was done while SHIFT was down */
  int hot_bank, shift_used, shift_seen_up; int64_t shift_t_us;
  uint64_t kd;                          /* the keys down as the player took them: the SHIFT layer is decided when a button goes down (mdj_key_down) */
  int ts_mode; uint32_t ts_pl, ts_start; /* TRACK SEARCH: the list the loaded track came from (mode 0 all tracks, 2 the playlist ts_pl) and its start (where it loaded) */
  int al_key; uint32_t al_in;           /* AUTO LOOP: the button that set a loop, and the loop's in-point (that button again exits it while it runs) */
  int roll; uint32_t roll_gen;          /* LOOP ROLL held: 1, 2 when it turned slip on itself; the load it began on */
  mdj_deck_t*deck_snap;                 /* the UI draws from a copy taken under the lock, so a 25 fps redraw never holds the audio thread (Addendum 51) */
  /* latency probe + self-tuning (Addendum 51): the main loop stamps transport events; the audio thread reports when the first
   * period rendered after one reaches the DAC, asks for a bigger buffer after an xrun while live */
  int64_t ev_t_us, ev_gap_us; uint32_t ev_seq; int ev_key;   /* ev_gap_us: the input-poll gap before the stamping read (the stamp is late by up to that) */
  /* audio thread <-> main loop, one writer each, single aligned words read and written as relaxed atomics (__atomic_*_n, __ATOMIC_RELAXED: on the
   * ARM926 one plain ldr or str each, no call, no lock — SAFETY D5), so that ThreadSanitizer sees no race: au_periods_want since 6g's second check's
   * L5, the other three since test player 6h (6g's fresh look, CHECK3_6G.md's L-b). The start's and the sim's accesses, with no audio thread, plain.
   * (Before, plain volatile words: from before Addendum 55, when the ARMv5 build's __sync helpers were not atomic) */
  volatile uint32_t au_xrun_seq;        /* audio thread writes: count of xruns while the outputs were live; the main loop remembers what it saw */
  volatile int au_periods_now;          /* audio thread writes: periods the PCM really runs with (the driver may round) */
  volatile int au_periods_want;         /* main loop writes: reopen the PCM with this many periods (0 = nothing asked); the audio thread reads it and clears a refused request */
  volatile uint32_t au_lat_frames;      /* audio thread writes: output frames between a render and the DAC on average, (periods + 1/2) x period: the fallback when the output clock has nothing to say */
  mdj_oc_t oc;                          /* where the DAC is (mdj_outclock.h, Addendum 55 review finding 4): the audio thread (the sim's render loop) records and publishes, the main loop reads */
  uint32_t oc_gen;                      /* the deck's generation for it: bumped under the lock whenever a->deck is set or cleared */
  uint32_t oc_last_jump;                /* the sim's render loop: the deck's jump_gen at its last period (the audio thread keeps its own) */
  volatile int oc_on;                   /* main loop writes: the clock is read (SYNC lit, or Pro DJ Link on with another device heard) — the audio thread asks
                                         * the driver for DELAY after every period only then, else as before Addendum 55, to time an event (second review, note 7:
                                         * a unit alone on its network, or with prolink=0 and SYNC off, uses ALSA as Addendum 54 did) */
  uint32_t au_xrun_seen; int64_t au_step_us; uint32_t mir_logged[4];   /* main loop: xruns already acted on, last step-up (one per 10 s at most); the mirror's
                                                                       * counters at its last line (app_mirror_log) */
  int audio_cli, cli_period, cli_periods, cli_rewind;   /* --audio PERIOD:PERIODS[:REWIND]: sticks across every settings load of this run (reviewer finding 1c) */
  uint16_t br_art[MDJ_ART_BROWSE*MDJ_ART_BROWSE]; uint32_t br_art_id; int br_art_ok;   /* browser: cached tile of the selected track */
  /* threads */
  volatile int run, dec_run; pthread_t dec_th, au_th;
  mdj_decprio_t dprio; uint32_t dprio_logged;   /* the decoder's priority (mdj_decprio.h, Addendum 75): its urgent stretches, and how many the minute's line has named */
  int urg_rule, rule_logged; char urg_letter;   /* test player 6f (DECISIONS Q203): the urgency rule in force (MDJ_DEC_RULE_*: the switch's file, app_urgency_poll), the one the
                                                 * minute's line named last, the letter its toast showed */
  int rec_said;                                 /* a recorder's flag waiting while the other records, said (app_rec_gate: bit 1 the jog recorder's, 2 the record's);
                                                 * bits 4 and 8 the same while the track is above 44.1 kHz (DECISIONS Q211: above 48 kHz; Q220) */
  /* the per-frame record (mdj_framerec.h, test player 6f): the ring and its flag's last look; the frame being drawn (its start, its
   * checkpoints, the decoder's urgency and the window's margins at its start, the deck's state as drawn) and the counts at the last frame's
   * flip; the decoder thread's own last getrusage (app_dec_step); the sim's FRAMEREC event, and the time it draws its frames at */
  mdj_fr_t fr; mdj_fr_rec_t fr_cur; int64_t fr_t0, fr_prev_t, fr_sec_us, fr_dec_ru_us, sim_fr_t; uint64_t fr_copy0; uint32_t fr_flips0;
  struct { uint32_t steps, dec_us, io_us, renders, under; } fr_last; int sim_framerec, vinyl_lit;
  uint32_t fr_stops; int64_t fr_rd_ru_us;   /* (test player 6f2) the silent stop's count at the last frame (0xffffffff: none yet); the 1 ms reader's last own sample */
  mdj_rot_t rot; uint32_t rot_logged; int64_t min_log_us;   /* the BROWSE knob's false counts dropped (mdj_rotary.h, Addendum 75); the minute's line (app_minute_log) */
  /* the 1 ms reader (mdj_reader.h, FINDINGS Addendum 78 §1): its state and mailbox (under the deck lock), its thread; rd_ctx: act_key runs
   * on the reader's behalf (under the lock), so it defers what is the main loop's (the pre-rolls: cues_dirty) and reads the reader's copy
   * of the settings; rd_logged: the reader's counters at the minute's last line */
  mdj_rd_t rd; pthread_t rd_th; int rd_thread, rd_ctx; uint32_t rd_logged[4], rd_pace_logged[2], rd_bank_said, pitch_applied;   /* the bank's flips the main loop has said; the fader level it acted on */
  /* the jog recorder (mdj_jogrec.h, FINDINGS Addendum 78 §2): the records (the reader stores into them under the lock), the main loop's
   * block and its last look at the flag; the sim's JOGREC event stands in for the flag file */
  mdj_jr_t jr; mdj_jr_poll_t jrp; int64_t jr_poll_us; int sim_jogrec;
  int sim_drain_block;                  /* sim: MDJ_SIM_DRAIN=block, the reader's mailbox taken once a render block (a slow main loop) instead of after each record */
  /* the START and STOP TIME knobs (test player 6c, mdj_knob.h; two since its follow-up, DECISIONS Q181): their calibrations (/tmp/mdj_knobcal),
   * [0] START, [1] STOP, their times on the CDJ's scale (knob_us, us; knob_have: worked out from a record), the raw bytes last logged and when;
   * the sim's knob bytes (KNOB), which every record it reads carries */
  mdj_knob_cal_t kcal[2]; uint32_t knob_us[2]; int knob_have; uint8_t knob_logged[3]; int knob_said; int64_t knob_log_us; uint8_t sim_knob[3];
  /* the sim's JOGFILE (test player 6c): a jog trace read by read (app_sim_jogfile); its reads' times (us from its start), counts (summed), touch
   * line and PLAY state, the next read, when it started and until when the frame heard is logged */
  struct { int n, i; struct mdj_jf_rd { int64_t t; int32_t c; uint8_t tl, pl; }*r; int64_t t0, end; } sim_jf;
  /* the sim's PUSH (test player 6b): the jog turned at a steady speed, read by read (app_sim_push) */
  struct { int on, ms, touched; int32_t dps; int64_t t0, next, end, done, h0, r0, n0; } sim_push;
  /* input state */
  mdj_input_t in, prev; int have_in; int64_t last_poll_us;
  /* sim */
  int sim; FILE*sim_out; const char*shots; int exit_code; uint32_t sim_stops, sim_stops_off; mdj_fb_t*sim_fb;   /* (sim_fb: the SHOT buffer, the LOADING screen's in the sim) */
  int settings_from_arg, stick_write;   /* --settings given (else MDJ/mdj_settings.txt on the stick); stick writable (no MDJ_READONLY) */
  mdj_myset_t myset; int myset_have;    /* rekordbox My Settings read from PIONEER *.DAT (mdj_mysetting.h) */
  char key_raw[16];                     /* the loaded track's key as the library has it (re-formatted when KEY DISPLAY changes) */
  char toast[48]; uint32_t toast_until_ms;
  uint32_t synced_cue;                  /* the CUE point the pre-roll cache was built for */
  int have_pitch;                       /* a fader position has been read (the sim never has one: keep 0.00 %) */
  /* USB hot-plug (Addendum 35): the device behind the mount, whether it is still there, the loaded track's path for the reopen */
  int stick_present, stick_fs; char stick_dev[96]; char mp3_path[512]; volatile int mp3_reopen; int under_at_gone; int sim_usb_absent;
  int under_total, under_offline;       /* sim statistics: underruns of every window this session, and those while the stick was out */
  int have_audio;                       /* ALSA opened (device) */
  int au_thread_err;                    /* ALSA opened but the audio thread did not start (its errno; Addendum 54) */
  uint32_t cur_track_id;                /* the library row the loaded track came from (0: a --track file), for play mode CONTINUE */
  /* giving the unit back (Addendum 42): a requested hand-over (reason; acted on outside the lock), SIGTERM, the
   * SHIFT+EJECT hold (armed once both were seen released), the stick's MDJ_STOCK checked once per insertion, heartbeat */
  const char*volatile handover; volatile sig_atomic_t term;
  mdj_hatch_t hatch; int hatch_checked;
  char hb_path[160]; int64_t hb_last_us;
  char ho_path[160];                    /* MDJ_HANDOVER: written FIRST on a hand-over, so the checker starts the stock app even if
                                         * the rest of the shutdown crashes or is killed (reviewer finding B4) */
  /* BEAT SYNC / MASTER over Pro DJ Link (Addendum 55; Addendum 53's own protocol before), the LINK port, the other MDJ's stick */
  mdj_sync_t sync; mdj_link_t link; int link_open, link_serving; int32_t fader_q16;   /* fader_q16: the fader's own pitch (the sync parks the deck's) */
  mdj_pl_t pl; mdj_plnet_t pln; int pln_open, pln_failed; int64_t pln_retry_us;      /* Pro DJ Link: our number's claim and the device table; the sockets and the beat thread */
  int pl_state_was; uint32_t pl_packet, pl_bad; uint8_t pl_onair; int64_t pl_log_us;  /* claim state last logged; our status counter; datagrams that did not parse; the mixer says our channel is on air */
  uint32_t pl_own_other;                /* datagrams of ours read from another of our addresses (dropped: mdj_pl_own; Addendum 60) */
  struct { uint32_t gen, jump_gen, pos, frame, pframe, sdone; int64_t idx, due_us, last_due, sidx, pnw; uint32_t posted, superseded, held, posted_fb; int held_this, hseg, fb; int64_t pass_us, post_us; } bt;   /* the beat last posted
                                        * to the beat thread: load, grid beat, when it is due (0 once gone), when it was due. Addendum 58 review: its frame and the window of
                                        * its occurrence (half a beat, or half the loop), as posted; beats superseded unsent and beats held, counted; the stretch of the output
                                        * clock its successor was found in (the trace); the sim: the post its beat thread last handled, the grid beat in the mailbox;
                                        * posted_fb: posts timed without the output clock (fb: the walk ran on app_dac_pos's estimate); pass_us, post_us: the last
                                        * pass's decision and the last post (the line a superseded beat logs, FINDINGS Addendum 60) */
  int64_t bc_due_us; uint32_t bc_sig;   /* our MDJ beacon: once a second, and at once when what it says changes */
  struct { int alive, playing, master, sync, grid; uint8_t num, mh; uint32_t bpm100, sync_n; int64_t origin_us, status_us, mh_us, beat_k; int8_t key, key_shift; } sp;   /* the sim's Pro DJ Link player */
  uint32_t load_gen;                    /* bumps per load: the beacon's track id for a --track file (a peer sees "a new track") */
  int key_sync; int8_t peer_key_seen;   /* KEY SYNC on: key_shift follows the master's sounding key (recomputed when either side changes) */
  mdj_lib_t rlib; int have_rlib; int browse_remote; uint32_t rlib_ip; int64_t rlib_mtime, rlib_size;   /* the peer's library, fetched to RAM */
  /* the LINK library job (review finding 4): the STAT, the fetch and the parse run on a worker thread so the main loop keeps the
   * screen, the input and the heartbeat going; app_link_poll() takes the result. lj_state and lj_cancel go through MDJ_LINK_GET/SET
   * (one writer each: the worker writes lj_state last, the main thread lj_cancel); the job's other fields are read after pthread_join. */
  pthread_t lj_th; int lj_running, lj_thread, lj_state, lj_cancel;
  struct { uint32_t ip; char name[20]; int have_prev, screen; uint32_t prev_ip; int64_t prev_mt, prev_size, mt, size; long bytes; int64_t us; char path[300]; mdj_lib_t lib; const char*msg; } lj;
  int64_t bad_pdb_size, bad_pdb_mtime, bad_pdb_ino;   /* the stick's export.pdb that parsed to no tracks: not parsed again every second until it changes */
  int track_remote;                     /* the loaded track streams from the peer's stick (no cue write-back, no hot-plug) */
  uint32_t peer_ip; char peer_name[16]; int64_t peer_seen_us;   /* the player we talk to for files: the master, else the first heard */
  int64_t sync_log_us; int sim_link;    /* sync log pacing; sim: the loopback file service is up (--link-serve) */
  int sim_mlock;                        /* sim: --mlock, every page pinned like the device's (Addendum 54) */
  int sim_net;                          /* sim: --net, on a real network (a test namespace): Pro DJ Link as on the box, the sim paced to the wall clock (Addendum 55) */
  int64_t sim_now_us;                   /* the sim's clock (rendered time) for the sync helpers called from event handlers */
  int64_t sim_postlate, sim_slow;       /* sim: POSTLATE, SLOWPASS (the next pass's beat posts, its beat decision, that long late: review F17) */
} app_t;

__attribute__((noinline,unused)) static int64_t now_us(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
/* the library the browser shows: the stick's, or the other player's over the LINK port (Addendum 53) */
static mdj_lib_t* app_lib(app_t*a){ return a->browse_remote?&a->rlib:&a->lib; }
static int app_have_lib(app_t*a){ return a->browse_remote?a->have_rlib:a->have_lib; }
static const char* app_root(app_t*a,int remote){ return remote?"/@link":a->stick; }   /* where a library row's paths hang: the mount, or the peer through mdj_fopen */
static void app_key_sync_update(app_t*a); static void app_link_leave(app_t*a); static void app_toast(app_t*a,const char*msg); static int app_ip_alive(app_t*a,uint32_t ip);
/* the source frame at the DAC now (Addendum 55 review finding 4): the output clock's — the audio thread's history of what it wrote and
 * DELAY after each write (mdj_outclock.h) — or, while that has nothing to say (the PCM restarting, a deck just loaded), the deck's
 * heard position minus the buffer's average depth, (periods + 1/2) periods. Minus sync_trim_us, what the DAC adds after the buffer
 * (BRINGUP §6b measures it). A position past an active loop's end is folded back into the loop. */
static int64_t app_now(app_t*a);
static uint32_t app_dac_pos(app_t*a,const mdj_deck_t*d){
  uint32_t pos=mdj_deck_heard_pos(d); if(!d->clk.playing) return pos;
  int64_t sf=d->clk.rate_q32<0?0:(((int64_t)d->clk.pitch_q16*d->clk.base_q16)>>16);   /* source frames per output frame, Q16 */
  int64_t trim=(int64_t)a->set.sync_trim_us*MDJ_OUT_RATE/1000000;                       /* output frames */
  uint32_t p; int64_t r;
  if(mdj_oc_dac(&a->oc,a->oc_gen,app_now(a),MDJ_OUT_RATE,&p)) r=(int64_t)p-((trim*sf)>>16);
  else r=(int64_t)pos-((((int64_t)__atomic_load_n(&a->au_lat_frames,__ATOMIC_RELAXED)+trim)*sf)>>16);
  if(r<0) r=0; if(d->loop_active&&d->loop_out!=MDJ_NOCUE&&d->loop_out>d->loop_in&&r>=(int64_t)d->loop_out) r=d->loop_in+(r-d->loop_in)%(d->loop_out-d->loop_in);
  return (uint32_t)r;
}
/* a period just rendered, as the output clock records it (one or two pieces): from the heard position before it (h0) and after it.
 * The rate is measured, h0 to h1 — with MASTER TEMPO or KEY SHIFT the stretcher's clock reads the source at another rate than the tempo
 * it is heard at, and a jog nudge or a ramp moves it too — unless the period held a jump or a loop wrap: then the tempo (a wrap is folded
 * back by the clock). A loop the playhead was BEFORE (an auto loop snapped to the next beat, a hot loop ahead) pulls it onto the loop's
 * in-point inside the render: that period is two pieces, before and from the in-point, so the beat there is placed (review finding 5). */
typedef struct { uint32_t h0, n; int32_t sf; } app_oc_piece_t;
static int app_oc_period(const mdj_deck_t*d,uint32_t h0,uint32_t n,int jumped,app_oc_piece_t*pc){
  pc[0].h0=h0; pc[0].n=n; pc[0].sf=0; if(!d->clk.playing||!n) return 1;
  uint32_t h1=mdj_deck_heard_pos(d); int64_t nom=((int64_t)d->clk.pitch_q16*d->clk.base_q16)>>16; if(d->clk.rate_q32<0) nom=-nom;
  int64_t dh=(int64_t)h1-(int64_t)h0, want=(nom*(int64_t)n)>>16, tol=(int64_t)n/2+64;
  if(!jumped&&dh-want<=tol&&want-dh<=tol){ pc[0].sf=(int32_t)((dh*65536)/(int64_t)n); return 1; }
  pc[0].sf=(int32_t)nom;
  if(nom>0&&d->loop_active&&d->loop_out!=MDJ_NOCUE&&h0<d->loop_in&&h1>=d->loop_in&&h1<d->loop_out){   /* pulled onto the in-point */
    int64_t m=(((int64_t)h1-d->loop_in)<<16)/nom;
    if(m>=(int64_t)n){ pc[0].h0=(uint32_t)((int64_t)h1-((nom*(int64_t)n)>>16)); return 1; }   /* pulled at the period's start: all of it from the in-point on */
    if(m>0){ pc[0].n=n-(uint32_t)m; pc[1].h0=d->loop_in; pc[1].n=(uint32_t)m; pc[1].sf=(int32_t)nom; return 2; } }
  return 1; }
/* ... and recorded: the first w frames of the period reached the queue (a short write drops the rest), piece by piece. The device's
 * audio thread and the sim both record through here, so the sim's sessions run what the device records (second review, finding 1:
 * the audio thread recorded the heard position before the render, not the in-point a loop had pulled it onto, and the loop's first
 * beat was never sent; the sim did it right). */
static void app_oc_record(mdj_oc_t*oc,const app_oc_piece_t*pc,int np,uint32_t w,int loop,uint32_t ls,uint32_t le,uint32_t g){
  for(int i=0;i<np&&w;i++){ uint32_t n=pc[i].n<w?pc[i].n:w; mdj_oc_block(oc,pc[i].h0,pc[i].sf,n,loop,ls,le,g); w-=n; } }
/* output frames from now until a change made now is heard (PLAY in phase seeks that far ahead): the output clock's lead — with
 * audio_rewind on, the seek is a jump that gives the queue back down to the margin (the audio thread's) — or the buffer's average */
static int64_t app_out_lead(app_t*a){
  int64_t fb=(int64_t)__atomic_load_n(&a->au_lat_frames,__ATOMIC_RELAXED);
  if(a->set.audio_rewind&&!a->sim){ int pn=__atomic_load_n(&a->au_periods_now,__ATOMIC_RELAXED); if(pn<=0) pn=a->set.audio_periods; uint32_t P=(uint32_t)a->set.audio_period, margin=P+P/2; if(pn>3&&(uint32_t)(pn-2)*P>margin) margin=(uint32_t)(pn-2)*P;
    return mdj_oc_lead_rewound(&a->oc,app_now(a),MDJ_OUT_RATE,(uint32_t)pn*P,margin,fb)+(int64_t)a->set.sync_trim_us*MDJ_OUT_RATE/1000000; }
  return mdj_oc_lead(&a->oc,app_now(a),MDJ_OUT_RATE,fb)+(int64_t)a->set.sync_trim_us*MDJ_OUT_RATE/1000000; }

/* the tempo range, Q16 (0.06 x 65536 for +-6 %): the sync clamps to it, and an armed tempo takeover gives way at its end */
static int32_t app_range_q16(const app_t*a){ return (int32_t)(65536*PITCH_RANGES[a->range_i]/100); }

/* ---------- giving the unit back (FINDINGS Addendum 42) ---------- */
static app_t*g_app;                                                   /* for the signal handler */
static void on_term(int sig){ (void)sig; if(g_app){ g_app->term=1; g_app->run=0; } }
/* the file the checker's watchdog looks for: re-created when missing, at most once a second */
static void app_heartbeat(app_t*a){
  if(!a->hb_path[0]) return; int64_t t=now_us(); if(t-a->hb_last_us<1000000) return; a->hb_last_us=t;
  if(access(a->hb_path,F_OK)!=0){ int fd=open(a->hb_path,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd>=0) close(fd); }
}
/* the player log is a file in RAM (/tmp is ramfs on the box: nothing bounds it but memory). The checker rotates it
 * between runs; this bounds a single run (reviewer finding B6). stdout and stderr share the one O_APPEND file. */
#define MDJ_LOG_CAP (1L<<20)
static void app_log_cap(void){
  struct stat st; if(fstat(2,&st)!=0||!S_ISREG(st.st_mode)||st.st_size<=MDJ_LOG_CAP) return;
  if(ftruncate(2,0)==0){ lseek(2,0,SEEK_SET); fprintf(stderr,"log: more than %ld bytes in this run: truncated\n",MDJ_LOG_CAP); }
}
/* is `path` a mount point? 1 yes, 0 no (its device equals its parent's: after a lazy umount it is the bare directory
 * again), -1 cannot tell (a stat failed). Callers act only on a definite answer: remounting on a "cannot tell" would stack
 * a new mount on the live one every second. */
static int path_is_mountpoint(const char*path){
  char parent[300]; snprintf(parent,sizeof parent,"%s/..",path); struct stat s1,s2;
  if(stat(path,&s1)!=0||stat(parent,&s2)!=0) return -1;
  return s1.st_dev!=s2.st_dev;
}
/* ask the main loop to leave with exit 42 (it acts outside the deck lock); the triggers live in mdj_hatch.h */
static void app_request_handover(app_t*a,const char*why){ if(!a->handover){ a->handover=why; a->run=0; } }
/* "rss 13412 kB (peak 13840 kB)" from /proc/self/status, for the load log line: the 64 MB box has no swap, so this is the
 * number to watch at bring-up (FINDINGS Addendum 34); empty where /proc is not mounted */
static const char* mem_str(void){ static char s[64]; s[0]=0; FILE*f=fopen("/proc/self/status","r"); if(!f) return s;
  char ln[128]; long rss=-1,hwm=-1,lck=0; while(fgets(ln,sizeof ln,f)){ if(!strncmp(ln,"VmRSS:",6)) rss=atol(ln+6); else if(!strncmp(ln,"VmHWM:",6)) hwm=atol(ln+6); else if(!strncmp(ln,"VmLck:",6)) lck=atol(ln+6); }
  fclose(f); if(rss>=0) snprintf(s,sizeof s,", rss %ld kB (peak %ld kB)%s",rss,hwm,lck>0?", locked":""); return s; }   /* "locked": mlockall is in force (VmLck counts reserved pages too, so the rss is the figure) */
/* the sim's RAM event (Addendum 54): rss is what the process holds in RAM, peak its high-water mark, locked what mlockall pinned
 * (the kernel counts a locked mapping whole, populated or not — on the box's 2.6.31 a PROT_NONE thread stack too — so rss is the RAM) */
static void app_ram_report(const char*label){ long rss=-1,hwm=-1,lck=-1; FILE*f=fopen("/proc/self/status","r");
  if(f){ char ln[128]; while(fgets(ln,sizeof ln,f)){ if(!strncmp(ln,"VmRSS:",6)) rss=atol(ln+6); else if(!strncmp(ln,"VmHWM:",6)) hwm=atol(ln+6); else if(!strncmp(ln,"VmLck:",6)) lck=atol(ln+6); } fclose(f); }
  fprintf(stderr,"ram: %s: rss %ld kB, peak %ld kB, locked %ld kB\n",label&&*label?label:"-",rss,hwm,lck); }
static int slurp_err;                                                                  /* why the last slurp failed (errno): absent, or there but unreadable */
static uint8_t* slurp(const char*p,long*n){ FILE*f=mdj_fopen(p,"rb"); if(!f){ slurp_err=errno; return 0; } fseek(f,0,SEEK_END); *n=ftell(f); fseek(f,0,SEEK_SET); uint8_t*d=malloc(*n>0?*n:1); if(!d||fread(d,1,*n,f)!=(size_t)*n){slurp_err=errno?errno:EIO;fclose(f);free(d);return 0;} fclose(f); return d; }

/* ---------- decoder thread ---------- */
/* one core, three jobs: the audio thread runs SCHED_FIFO (nothing the screen or the decoder does can
 * delay a period), the decoder runs niced (its bursts after a seek yield to input/UI) unless it is short of 4 s ahead or 7 s behind
 * (test player 6d; its near margins until then), when it outweighs the ordinary threads (mdj_decprio.h, Addendum 75), the main loop (input, screen, LEDs) is an ordinary
 * thread. Failures are silent: the sim and non-root runs just stay normal. */
#define MDJ_AUDIO_PRIO 50                                                         /* the audio thread's SCHED_FIFO priority */
/* (On the unit the player runs as root, which may set it. Since test player 6f2 the window's store relies on it: the decoder frees a cue slot's buffer
 * the audio thread reads without a lock, safe only because no ordinary thread runs inside one of its renders on the one core; mdj_pcm_aft_size, SAFETY
 * D5, the check's low L1. So since release A60's review (its low L2) the answer is kept, one word of the audio thread's (0 not asked yet, 1 granted,
 * else the refusal's error, negated): the device's decoder thread frees such a buffer only while it is 1 (dec_thread gives the window the word), and
 * the main loop says a refusal once (app_au_rt_say). A refusal is not an error otherwise: the sim, a run without root) */
static volatile int g_au_fifo;
static void thread_prio_audio(void){ struct sched_param sp={.sched_priority=MDJ_AUDIO_PRIO}; int e=pthread_setschedparam(pthread_self(),SCHED_FIFO,&sp); __atomic_store_n(&g_au_fifo,e?-e:1,__ATOMIC_RELAXED); }
static void app_au_rt_say(void){ static int said; int v=__atomic_load_n(&g_au_fifo,__ATOMIC_RELAXED); if(v>=0||said) return; said=1;
  fprintf(stderr,"audio: SCHED_FIFO %d refused (%s): the cue parts stay 0.544 s, no buffer it reads is freed (SAFETY D5)\n",MDJ_AUDIO_PRIO,strerror(-v)); }
_Static_assert(MDJ_DEC_BACKROOM==MDJ_PCM_BACKCHUNK*1152,"mdj_decprio.h's back-fill room is mdj_pcm.h's chunk");
_Static_assert(MDJ_RD_PRIO>0&&MDJ_RD_PRIO<MDJ_AUDIO_PRIO,"the 1 ms reader runs below the audio thread (mdj_reader.h; FINDINGS Addendum 78 §12)");
/* the per-frame record's counts (mdj_framerec.h, test player 6f), each kept by one thread in words of its own and read by the main loop as
 * single words, only while a recording runs: the decoding thread's (the device's decoder thread, the sim's main loop) steps, their wall time
 * and the part reading the stick (us), the last step's kind (MDJ_PCM_K_*) and, once a second, its own getrusage (involuntary and voluntary
 * context switches, CPU ms); the audio thread's periods rendered and the longest since the main loop last took it (an exchange), us, its
 * wait for the deck lock included — no lock, no allocation and no print there (SAFETY D5) */
static struct { volatile uint32_t steps, dec_us, io_us, kind, ru[3]; } g_fr_dec;
static struct { volatile uint32_t renders, max_us; } g_fr_au;
static volatile uint32_t g_fr_ru[2][3];   /* (test player 6f2) the 1 ms reader's [0] and the audio thread's [1] own counts, each that thread's words */
/* a thread's own counts (the per-frame record's once-a-second sample: getrusage, RUSAGE_THREAD, a system call that takes no lock the thread
 * could wait on), into its three words as plain stores: involuntary and voluntary context switches, CPU ms. Since test player 6f2 also from the
 * 1 ms reader and the audio thread, outside the deck lock, once a second while a recording runs: no allocation, no lock, no print (SAFETY D5) */
static void app_fr_ru(volatile uint32_t*w){ struct rusage u; if(getrusage(RUSAGE_THREAD,&u)) return;
  __atomic_store_n(&w[0],(uint32_t)u.ru_nivcsw,__ATOMIC_RELAXED); __atomic_store_n(&w[1],(uint32_t)u.ru_nvcsw,__ATOMIC_RELAXED);
  __atomic_store_n(&w[2],(uint32_t)((u.ru_utime.tv_sec+u.ru_stime.tv_sec)*1000+(u.ru_utime.tv_usec+u.ru_stime.tv_usec)/1000),__ATOMIC_RELAXED); }
/* one decoder step. The reopen after a stick re-insert happens here, on the only thread that touches the MP3 stream. */
static int app_dec_step(app_t*a){
  if(a->mp3_reopen){ a->mp3_reopen=0; a->win.pr_pos=-1;                          /* (the source re-seeks where it was: a before part's next piece seeks too) */
    if(mdj_src_reopen(&a->mp3,a->mp3_path)==0) fprintf(stderr,"usb: track reopened, decoding resumes\n");
    else fprintf(stderr,"usb: %s is not on this stick, the loaded track stays offline\n",a->mp3_path); }
  if(!__atomic_load_n(&g_fr_on,__ATOMIC_RELAXED)) return mdj_pcm_fill_step(&a->win);
  int64_t t0=now_us(); uint32_t io0=g_src_io_us; int r=mdj_pcm_fill_step(&a->win); int64_t t1=now_us();
  __atomic_store_n(&g_fr_dec.steps,g_fr_dec.steps+1,__ATOMIC_RELAXED); __atomic_store_n(&g_fr_dec.dec_us,g_fr_dec.dec_us+(uint32_t)(t1-t0),__ATOMIC_RELAXED);
  __atomic_store_n(&g_fr_dec.io_us,g_fr_dec.io_us+(g_src_io_us-io0),__ATOMIC_RELAXED); __atomic_store_n(&g_fr_dec.kind,(uint32_t)(r?a->win.kind:MDJ_PCM_K_IDLE),__ATOMIC_RELAXED);
  if(!a->sim&&t1-a->fr_dec_ru_us>=1000000){ a->fr_dec_ru_us=t1; app_fr_ru(g_fr_dec.ru); }   /* (the decoder thread's own: RUSAGE_THREAD) */
  return r; }
static void* dec_thread(void*arg){ app_t*a=arg; mdj_pcm_t*w=&a->win; w->rt=&g_au_fifo; mdj_decprio_init(&a->dprio,(int)syscall(SYS_gettid));   /* (a cue part's
                                                                                    * buffer freed only while the audio thread runs SCHED_FIFO: release A60's review, its L2) */
  a->dprio.near=w->near;                                                          /* (rules B and N: the window's near margin; test player 6f, DECISIONS Q203) */
  while(a->dec_run){ mdj_decprio_update(&a->dprio,w->seek_req,w->want,w->base,w->len,w->total,w->ahead_lo,w->ahead_hi,w->behind_lo,w->keep_behind,w->cap,w->rev);   /* nice -5 while short of 4 s ahead or 7 s behind, else 10 */
    if(!app_dec_step(a)) usleep(2000); } return 0; }

/* ---------- cue write-back ---------- */
static int app_cue_frames(app_t*a,uint32_t*cf,int*nb);
/* 0, or the errno of a failed remount (EACCES on a write-protected stick). On the unit's kernel a read-write one succeeds on NTFS,
 * which stays read-only, and on a FAT an error set read-only, making it writable (ninth review stick-3, stick-1). A replaced file
 * still held open (mdj_fsync.h: a replace not known to be on the stick) is let go once the read-only remount has synced the stick:
 * on the unit's kernel that remount syncs, then fails with EBUSY while the file is open (do_remount_sb, fs_may_remount_ro), and
 * the one after it makes the stick read-only (the check of review finding F2). The sim's remount does nothing, fails the same way
 * while a file is held, and with MDJ_SIM_ROFAIL=n fails its next n read-only remounts with EIO (review finding F15's leg). */
static int app_remount(app_t*a,int rw){
  if(a->sim){ static int left=-1; if(left<0){ const char*e=getenv("MDJ_SIM_ROFAIL"); left=e?atoi(e):0; }
    if(!rw&&mdj_replace_held()) return EBUSY;
    if(!rw&&left>0){ left--; return EIO; }
    return 0; }
  return mount(0,a->stick,0,MS_REMOUNT|MS_NOATIME|(rw?0:MS_RDONLY),0)==0?0:errno?errno:EIO; }
/* 1 when the kernel has set the stick's FAT read-only: a write access to its folder refused EROFS (2.6.31's faccessat and
 * inode_permission answer from the mount's read-only flag, which the FAT driver sets when it finds the FAT inconsistent: its default
 * errors=remount-ro, fat_fs_error) on a vfat mount the player made read-write for the write it has just done. The player's next
 * read-write remount cleared that flag, so the settings' and the cues' retries wrote to the damaged FAT again (the ninth review's
 * stick-1). NTFS, read-only on the unit's kernel whatever is asked, is left to its three tries (tests/stickwrite_test.c 11); the
 * sim mounts nothing, and its stick counts as vfat (tests/stickmount_test.c answers the access) */
static int app_stick_kro(app_t*a){ return (a->sim||a->stick_fs==1)&&access(a->stick,W_OK)!=0&&errno==EROFS; }
static int app_stick_rw(app_t*a,int rw){
  if(!rw&&a->stick_write&&app_stick_kro(a)){ a->stick_write=0; a->cue_write=0;     /* the player had made it read-write: the kernel made it read-only meanwhile */
    fprintf(stderr,"usb: the kernel made %s read-only during a write (a damaged FAT?): nothing more is written to it until it is re-inserted\n",a->stick); }
  int held=rw?0:mdj_replace_held(), e=app_remount(a,rw);
  if(a->sim&&rw&&!e){ const char*s=getenv("MDJ_SIM_RWFAIL"); if(s&&*s) e=atoi(s); }   /* sim hook: =errno makes every read-write remount fail (13:
                                                                                       * EACCES, a write-protected stick; NTFS's succeeds: above), which the
                                                                                       * sim's own remount cannot — the one state stick-2 was raised for
                                                                                       * (tests/stickwrite_test.c; read each time, so a leg can end it) */
  if(held){ mdj_replace_release(); int e2=e?app_remount(a,rw):0;
    fprintf(stderr,"usb: the stick synced with %d replaced file(s) held open (the remount: %s), then let go\n",held,e?strerror(e):"ok"); e=e2; }
  if(e) fprintf(stderr,"remount %s %s: %s\n",rw?"rw":"ro",a->stick,strerror(e));
  return e; }
/* settings live on the stick as MDJ/mdj_settings.txt (like a CDJ's MY SETTINGS on USB; the stock UBIFS
 * settings volume is mounted by the stock app itself, so it does not exist while we run — and the
 * player never touches the NAND). Debounced by the caller; written through the same remount as the
 * cue write-back; since Addendum 58's eighth review (stick-2) EVERY failed try — the read-write remount, an MDJ/ that cannot
 * be made durable, or the write itself — is counted towards the same three a mount, 10 s apart (app_settings_flush), each
 * logged and the third said on the screen, with the change left pending; not on every pass of the main loop. Only
 * `--settings PATH` (a file that is not on the stick) still drops a failed write with one log line. */
static void app_apply_settings(app_t*a){ a->zoom_i=a->set.zoom_i%MDJ_ZOOM_N; a->elapsed=a->set.elapsed; a->range_i=a->set.range_i&3; a->trim_mode=a->set.trim_mode; if(a->have_track) a->wave.mode=a->set.wave_mode; }
static void app_toast(app_t*a,const char*msg){ snprintf(a->toast,sizeof a->toast,"%s",msg); a->toast_until_ms=(uint32_t)((now_us()-a->t0_us)/1000)+2500; a->meta.toast=a->toast; a->meta.toast_until_ms=a->toast_until_ms; fprintf(stderr,"toast: %s\n",msg); }
/* hot cue pad/marker colours: rekordbox's (HOT CUE COLOR on) or the CDJ default green, loops amber */
static void app_hotcue_colours(app_t*a,mdj_deck_t*dk){
  for(int i=0;i<a->cues.n;i++){ const mdj_cue_t*c=&a->cues.c[i]; if(c->hot<1||c->hot>MDJ_HOTCUES) continue; int n=c->hot-1; if(dk->hot[n]==MDJ_NOCUE) continue;
    if(a->set.hotcue_color){ mdj_cue_rgb(c,&dk->hot_rgb[n][0],&dk->hot_rgb[n][1],&dk->hot_rgb[n][2]); dk->hot_has_rgb[n]=1; }
    else { int lp=dk->hot_out[n]!=MDJ_NOCUE; dk->hot_rgb[n][0]=lp?0xff:0x1a; dk->hot_rgb[n][1]=lp?0x8c:0xff; dk->hot_rgb[n][2]=0x00; dk->hot_has_rgb[n]=1; } }   /* CDJ with HOT CUE COLOR off: cues green, loops orange */
}
/* the brake's and the start's times into the deck (VINYL SPEED ADJUST, Addendum 35; test player 6c): on a unit whose panel has the START and STOP
 * TIME knobs, once a record has been read, the STOP knob's time the brake's and the START knob's the start's, on the CDJ's scale, and no VINYL
 * SPEED ADJUST, which the CDJ-2000NXS2 does not have (6c's follow-up, DECISIONS Q181; mdj_knob.h); elsewhere the settings' brake_ms, start_ms
 * and vsa_mode. In output frames: the ramps count the frames rendered (they took the source's rate before, 8.8 % long for a 48 kHz track). The
 * lock held */
static void app_ramp_frames(app_t*a,mdj_deck_t*dk){ uint32_t b=(uint32_t)a->set.brake_ms*1000u, st=(uint32_t)a->set.start_ms*1000u; int vsa=a->set.vsa_mode;
  if(mdj_knob_unit(a->unit_type)&&a->knob_have){ st=a->knob_us[0]; b=a->knob_us[1]; vsa=0; }
  dk->brake_frames=(int)((uint64_t)b*MDJ_OUT_RATE/1000000u); dk->start_frames=(int)((uint64_t)st*MDJ_OUT_RATE/1000000u); dk->vsa_mode=vsa; }
/* push the settings that live in the deck / waveform / meta objects (after a load or a settings change) */
static void act_pitch(app_t*a,uint32_t raw);
static void app_push_settings(app_t*a){
  a->wave.mode=a->set.wave_mode; a->wave.pos_left=a->set.wave_pos; a->wave.overview_half=a->set.overview_half; a->meta.time_scale=!a->set.wave_phrase;
  if(a->have_track) mdj_keyname_format(a->key_raw,a->set.key_alnum,a->meta.key,sizeof a->meta.key);
  pthread_mutex_lock(&a->mx);                                                        /* the deck under its lock: the audio thread renders it and, since test player 6a, the
                                                                                    * 1 ms reader acts on it at any time (FINDINGS Addendum 78 §1); every caller runs without the lock, and
                                                                                    * this wrote the deck unlocked before. Nothing here allocates or waits */
  if(a->deck){ mdj_deck_t*dk=a->deck; dk->quantize=a->set.quantize; dk->quantize_beat=a->set.quantize_beat; mdj_vinyl_set(dk,a->set.vinyl); mdj_master_tempo(dk,a->set.master_tempo); dk->autoloop_i=a->set.autoloop_beats_i; app_hotcue_colours(a,dk); if(a->have_pitch) act_pitch(a,a->in.pitch);
    app_ramp_frames(a,dk);
    dk->scratch_model=a->set.scratch_model; dk->sc_window=(uint32_t)a->set.scratch_window; dk->sc_corr_us=(uint32_t)a->set.scratch_corr_ms*1000u; }
  pthread_mutex_unlock(&a->mx);
}
/* rekordbox My Settings -> ours (fields the files do not carry stay as they are) */
static void app_apply_myset(app_t*a){
  const mdj_myset_t*m=&a->myset; mdj_settings_t*s=&a->set;
  if(m->quantize>=0) s->quantize=m->quantize; if(m->quantize_beat>=0) s->quantize_beat=m->quantize_beat; if(m->auto_cue>=0) s->auto_cue=m->auto_cue; if(m->auto_cue_level>=0) s->auto_cue_level=m->auto_cue_level;
  if(m->time_mode>=0) s->elapsed=!m->time_mode; if(m->jog_mode>=0) s->vinyl=m->jog_mode; if(m->master_tempo>=0) s->master_tempo=m->master_tempo; if(m->tempo_range>=0) s->range_i=m->tempo_range&3;
  if(m->hotcue_color>=0) s->hotcue_color=m->hotcue_color; if(m->hotcue_autoload>=0) s->hotcue_autoload=m->hotcue_autoload; if(m->play_mode>=0) s->play_mode=m->play_mode;
  if(m->eject_lock>=0) s->load_lock=m->eject_lock; if(m->vinyl_speed_adjust>=0) s->vsa_mode=m->vinyl_speed_adjust;
  if(m->beat_jump>=0) s->beatjump=m->beat_jump&7; if(m->waveform_divisions>=0) s->wave_phrase=m->waveform_divisions;
  if(m->waveform_color>=0) s->wave_mode=(m->waveform_color==4)?1:(m->waveform_color==1)?2:0; if(m->key_display>=0) s->key_alnum=(m->key_display==2); if(m->waveform_position>=0) s->wave_pos=(m->waveform_position==2); if(m->overview_waveform>=0) s->overview_half=(m->overview_waveform==1);
  app_apply_settings(a); app_push_settings(a); mdj_settings_touch(s,now_us());
}
/* ours -> rekordbox's files (MY SETTINGS SAVE): what a CDJ would then load from this stick */
static void app_settings_to_myset(const app_t*a,mdj_myset_t*m){
  mdj_myset_clear(m); const mdj_settings_t*s=&a->set; if(a->myset_have) *m=a->myset;   /* keep the fields we do not own */
  m->quantize=s->quantize; m->quantize_beat=s->quantize_beat; m->auto_cue=s->auto_cue; m->auto_cue_level=s->auto_cue_level; m->time_mode=!s->elapsed; m->jog_mode=s->vinyl; m->master_tempo=s->master_tempo; m->tempo_range=s->range_i&3;
  m->hotcue_color=s->hotcue_color; m->hotcue_autoload=s->hotcue_autoload; m->play_mode=s->play_mode; m->beat_jump=s->beatjump&7; m->waveform_divisions=s->wave_phrase;
  m->eject_lock=s->load_lock; m->vinyl_speed_adjust=s->vsa_mode;
  m->waveform_color=s->wave_mode==1?4:s->wave_mode==2?1:3; m->key_display=s->key_alnum?2:1; m->waveform_position=s->wave_pos?2:1; m->overview_waveform=s->overview_half?1:2;
}
/* load PIONEER/MYSETTING*.DAT: forced (the key / sim event), or at mount when rb_settings=1 and the files are newer than MDJ/mdj_settings.txt */
static int app_rb_settings(app_t*a,int force){
  char p[640]; struct stat st,so; snprintf(p,sizeof p,"%s/PIONEER/MYSETTING.DAT",a->stick);
  if(stat(p,&st)!=0){ if(force) app_toast(a,"NO MY SETTINGS ON USB"); return 0; }
  int ours=!a->settings_from_arg&&stat(a->set.path,&so)==0; int newer=!ours||st.st_mtime>so.st_mtime;
  if(!force&&!(a->set.rb_settings&&newer)) return 0;
  if(!mdj_myset_load(&a->myset,a->stick)){ if(force) app_toast(a,"MY SETTINGS: BAD FILE"); return 0; }
  a->myset_have=1; app_apply_myset(a);
  fprintf(stderr,"my settings: loaded rekordbox %s (files %d/3)%s: quantize %d/%d auto cue %d lvl %d %s %s mt %d range %d colours %d jump %d wave %d key %s pos %s overview %s\n",a->myset.version,(a->myset.have&1)+((a->myset.have>>1)&1)+((a->myset.have>>2)&1),force?" (requested)":" (newer than MDJ/mdj_settings.txt)",
          a->set.quantize,a->set.quantize_beat,a->set.auto_cue,a->set.auto_cue_level,a->set.elapsed?"ELAPSED":"REMAIN",a->set.vinyl?"VINYL":"CDJ",a->set.master_tempo,a->set.range_i,a->set.hotcue_color,a->set.beatjump,a->set.wave_mode,a->set.key_alnum?"alnum":"classic",a->set.wave_pos?"left":"centre",a->set.overview_half?"half":"full");
  app_toast(a,"MY SETTINGS LOADED"); return 1;
}
/* make a folder `dir` just made on the stick durable before anything is made in it (Addendum 58 second review S1; the sixth and
 * seventh reviews' stick-1). On 2.6.31 vfat a folder made in this mount has its blocks on its parent's buffer list, which an
 * fsync of the folder itself does not write: a temp file's deleted entry then stayed in RAM while the renamed file's new entry
 * reached the stick (two entries naming one chain until the remount), and a nested folder (MDJ/diag/N) was named on the stick
 * over whatever bytes its reused cluster held. So fsync a clean folder for the FAT (PIONEER/: the cluster taken), then the
 * parent of each level from `dir` up to the stick root (the first writes `dir`'s entry and its own cluster). Between calls that
 * leaves no state in which a named folder's cluster is old for one new level only: were `dir`'s parent new as well, its fsync
 * would write its own entry before the fsync above it wrote its cluster (the seventh review's stick-1). So the callers make one
 * level at a time, each made durable before anything is made in it (app_mdj_dir; app_diag). 0 = durable; -1 (errno set) if a
 * fsync fails: the caller must not make anything in `dir`. A missing PIONEER/ stops it too (the FAT is not committed first): a
 * cue or settings write is on a rekordbox stick, which has it, and app_diag looks for it first (the seventh review's stick-4).
 * `left`: the levels the caller still makes below `dir` before it writes (0: it writes in `dir`). One copy, not inlined. */
__attribute__((noinline)) static int app_fsync_chain(app_t*a,const char*dir,int left){ char p[640];
  if(a->sim){ const char*e=getenv("MDJ_SIM_FSYNC_FAIL"); if(e&&atoi(e)>left){ errno=EIO; return -1; } }   /* sim hook: =n fails the last n levels' FAT fsync (1: the folder written in), as a pull does (sixth review stick-6) */
  snprintf(p,sizeof p,"%s/PIONEER/.",a->stick); if(mdj_fsync_dir_of(p)) return -1;
  snprintf(p,sizeof p,"%s",dir); size_t sl=strlen(a->stick);
  while(strlen(p)>sl){ if(mdj_fsync_dir_of(p)) return -1; char*s=strrchr(p,'/'); if(!s) break; *s=0; }   /* mdj_fsync_dir_of(p) fsyncs p's parent; walk up to the stick root */
  return 0; }
/* MDJ/ on the stick for the cue and settings writes, made durable before anything is created in it (above). Every time, EEXIST
 * too: cheap, and the mount may be the one that made it. 0 = durable; -1 when the mkdir (other than EEXIST) or a fsync failed
 * (Addendum 58 sixth review stick-6: app_save_cues then treats it as a failed try with nothing staged, app_settings_flush keeps
 * the settings pending). */
static int app_mdj_dir(app_t*a,const char*mdj){
  if(mkdir(mdj,0755)!=0&&errno!=EEXIST) return -1;
  return app_fsync_chain(a,mdj,0); }
/* every mount and remount of the stick, counted: the settings back-off below gives up "until the stick is mounted again", and
 * before Addendum 58's eighth review (stick-1) it read a->set.dirty_since_us instead, which the long-EJECT remount
 * (app_stick_remount) does not touch and which a re-insert whose library does not load does not reach — so the give-up outlived
 * every remount for the rest of the power-on, and the log line, FINDINGS §1.2 and the §14 row all said otherwise. Bumped where
 * the mount is taken up: app_mount_stick's settings reload and app_stick_remount. */
static unsigned g_stick_mounts;
/* the stick is (back) under a->stick: re-arm the settings back-off, and bring a change the third failure parked back within
 * reach of the main loop's debounce. The pending change itself is kept — a mount that reloads the stick's own settings drops it
 * (app_mount_stick), a remount keeps it and tries again. The debounce is only ever brought nearer, never put off: a mount that
 * keeps vanishing calls this once a second (the main loop's app_stick_remount), and setting it to `now` each time held the
 * change 2 s out of reach for as long as that lasted — neither written nor said to be unwritten (this review's fix-up round). */
static void app_settings_rearm(app_t*a){
  g_stick_mounts++;
  if(a->set.dirty){ int64_t t=a->sim?a->sim_now_us:now_us(); if(a->set.dirty_since_us>t) a->set.dirty_since_us=t; } }
/* a settings write that could not be done: the change stays pending in RAM, the try is counted (at most three a mount, 10 s
 * apart: the main loop flushed on every ~2 ms pass before, a remount, a mkdir and a log line each time — Addendum 58 seventh
 * review stick-2), each try logged, and the third tells the screen, once a mount, as the cue write-back does (app_save_cues:
 * every failing exit of it toasts). Each failed try moves dirty_since_us on (the main loop's debounce waits for it), the third
 * out of reach until a mount or remount re-arms (app_settings_rearm). `ro`: the stick itself could not be made writable.
 * `e`: errno, or 0 when the save reported none — a settings file that is not ours (UTF-16, RTF, a NUL byte: mdj_settings_save
 * refuses to overwrite it and logs that reason itself), where naming an errno invented one ("Input/output error": this
 * review's fix-up round), so the line points at the reason above it instead. */
static void app_settings_failed(app_t*a,int*fails,int e,int ro,const char*what){
  (*fails)++; int last=*fails>=3||!a->stick_write;                                   /* !stick_write: the kernel made the stick read-only during this try
                                                                                    * (app_stick_rw): no more tries until it is re-inserted (stick-1) */
  fprintf(stderr,"settings: %s (%s): settings stay pending (try %d of 3%s)\n",what,e?strerror(e):"the reason is in the line above",*fails,last?"; not again until the stick is mounted again":", the next in 10 s");
  if(last) app_toast(a,ro||e==EROFS||!a->stick_write?"USB READ-ONLY: SETTINGS NOT SAVED":"USB WRITE ERROR: SETTINGS NOT SAVED");
  a->set.dirty_since_us=!last?(a->sim?a->sim_now_us:now_us())+8000000:INT64_MAX/2; }   /* (the sim's clock in a sim: tests/stickwrite_test.c drives it) */
static void app_settings_flush(app_t*a){
  if(!a->set.dirty) return;
  if(!a->settings_from_arg&&(!a->stick_write||!a->stick_present)) return;                /* MDJ_READONLY, no stick yet, or stick gone: stays pending in RAM */
  static int fails; static unsigned seen;
  if(!a->settings_from_arg){
    if(seen!=g_stick_mounts){ seen=g_stick_mounts; fails=0; }                             /* mounted again: three more tries */
    if(fails>=3) return;                                                                 /* (the shutdown's flush too) */
    /* the stick that cannot be made writable is a failed try of its own (the eighth review's stick-2: the result was dropped on
     * the floor, and on a read-only mount that already holds MDJ/ the mkdir then returns EEXIST, not EROFS — 2.6.31
     * sys_mkdirat's lookup_create answers before mnt_want_write — and an fsync of a folder on a read-only mount succeeds, so
     * app_mdj_dir said durable, the try counter was reset and the save below dropped the change with one log line) */
    int rwe=app_stick_rw(a,1);
    if(rwe){ app_settings_failed(a,&fails,rwe,1,"the stick cannot be made writable"); return; }   /* (left read-only, as app_save_cues does) */
    char d[300]; snprintf(d,sizeof d,"%s/MDJ",a->stick);
    if(app_mdj_dir(a,d)!=0){ int e=errno; app_stick_rw(a,0);                            /* (sixth review stick-6: nothing written, still dirty) */
      app_settings_failed(a,&fails,e,0,"MDJ/ could not be made durable on the stick"); return; } }
  errno=0; int sv=mdj_settings_save(&a->set);
  if(sv>0&&a->settings_from_arg){ a->set.dirty=0; sv=0; }                               /* --settings PATH: not the stick, taken as saved as before */
  if(sv){ int e=errno;                                                                  /* 0: the save named the reason itself (app_settings_failed) */
    if(a->settings_from_arg){ fprintf(stderr,"settings: could not write %s\n",a->set.path); a->set.dirty=0; return; }   /* --settings PATH: not the stick, dropped as before */
    char w[340]; snprintf(w,sizeof w,sv>0?"%s is not known to be on the stick":"could not write %s",a->set.path); app_stick_rw(a,0);   /* sv 1: replaced, a
                                                                                    * fsync failed (the ninth review's stick-2: counted saved before, as the cue
                                                                                    * path's same state never was): a failed try, the change pending */
    app_settings_failed(a,&fails,e,0,w); return; }
  fails=0;
  if(!a->settings_from_arg) app_stick_rw(a,0);                                          /* (the file fsync'd by mdj_settings_save: no sync(), R8) */
}
/* a cue edit the player will not write is said in the log and on the screen (one could vanish without a word: Addendum 58 review
 * finding F16) — not in a sim run without --save-cues, which writes nothing by design */
static void app_cue_dropped(app_t*a,uint32_t gen,const char*why,const char*toast){
  pthread_mutex_lock(&a->mx); a->saved_gen=gen; pthread_mutex_unlock(&a->mx);
  if(a->sim&&!a->sim_save_cues) return;
  fprintf(stderr,"cues: not written: %s\n",why); if(toast) app_toast(a,toast); }
/* export the deck's cue list (merged with the rekordbox metadata it was loaded with) and write both ANLZ files */
static int app_save_cues(app_t*a,int64_t now){
  if(!a->stick_present) return -1;                                       /* stick gone: stays pending for when it is back (tested first: write-back is off
                                                                          * while the stick is out, and an edit still pending 1.5 s after the pull was
                                                                          * marked saved and never written: Addendum 58 review finding F16) */
  mdj_cues_t E; uint32_t gen; mdj_anlz_file_t*F=a->anlz;
  pthread_mutex_lock(&a->mx); if(!a->deck||!a->have_track){ pthread_mutex_unlock(&a->mx); return 0; } mdj_deck_export_cues(a->deck,&a->cues,&E); gen=a->deck->cue_gen; pthread_mutex_unlock(&a->mx);
  if(!a->cue_write){ int first=a->wb_off_gen!=a->load_gen; a->wb_off_gen=a->load_gen;        /* off by choice (cue_write=0, MDJ_READONLY): said once a load,
                                                                                            * not at every pad press of BRINGUP's calibration (second review S27) */
    app_cue_dropped(a,gen,"cue write-back is off",first?"CUES NOT SAVED: WRITE-BACK OFF":0); return 0; }
  if(!F[0].path[0]&&!F[1].path[0]){ app_cue_dropped(a,gen,a->cue_other?"the stick holds another file at this track's path":a->track_remote?"the track is on the other player's stick":"the track had no ANLZ file at load",
                                                    a->cue_other?"OTHER USB: CUES NOT SAVED":a->track_remote?"CUES NOT SAVED: LINK TRACK":"CUES NOT SAVED: NO ANLZ FILE"); return 0; }
  if(a->cue_lossy){ char w[96]; snprintf(w,sizeof w,"the player holds this track's cue list only in part (%d left out)",a->cue_lossy);
    app_cue_dropped(a,gen,w,a->cue_damaged?"CUES NOT SAVED: FILE DAMAGED":"CUES NOT SAVED: LIST TOO BIG"); return 0; }
  /* both files read and checked before the stick is made writable: each must still be the file the track was loaded from
   * (or last written), not another stick's at the same path (Addendum 58: a pending write after a stick swap overwrote that
   * stick's) and not gone (review finding F14: that stick was made writable and given an MDJ folder, the write retried) */
  uint8_t*d[2]={0,0}; long n[2]={0,0}; int r[2], res[2]={2,2}, err=0;
  for(int k=0;k<2;k++) r[k]=F[k].path[0]?mdj_anlz_read_for_write(F[k].path,F[k].fp,F[k].alt,&d[k],&n[k]):2;
  if(r[0]==-2||r[1]==-2){ free(d[0]); free(d[1]); F[0].path[0]=F[1].path[0]=0; a->cue_other=1; pthread_mutex_lock(&a->mx); a->saved_gen=gen; pthread_mutex_unlock(&a->mx);
    fprintf(stderr,"cues: the stick's %s is not the file this track was loaded from, or is gone (another stick?): not written, no cue write-back for this track\n",r[0]==-2?"DAT":"EXT");
    app_toast(a,"OTHER USB: CUES NOT SAVED"); return -1; }
  if(r[0]>=0&&r[1]>=0&&(r[0]==0||r[1]==0)){                                                       /* a file that cannot be read: neither is written (retried below);
                                                                                                    * none to write: the stick is not made writable (F14) */
    /* a stick that cannot be written is not retried every 1.5 s for the rest of the set (two log lines and a sync() each
     * time, in RAM: reviewer finding B6): write-back is off until the stick is re-inserted, and the screen says so */
    int rwe=app_stick_rw(a,1);
    if(rwe){ free(d[0]); free(d[1]); a->cue_save_errors++; a->cue_write=0; pthread_mutex_lock(&a->mx); a->saved_gen=gen; pthread_mutex_unlock(&a->mx);
      fprintf(stderr,"cues: %s cannot be written (%s): cue write-back off until the stick is re-inserted\n",a->stick,strerror(rwe));
      app_toast(a,"USB READ-ONLY: CUES NOT SAVED"); return -1; }
    /* the temp files live in the player's folder on the stick, not beside rekordbox's files — when the files are on the stick
     * (one filesystem: the rename holds); a --track sim's files are not, and keep theirs beside them. Both are written before
     * either is renamed (mdj_anlz_write_pair: a full stick changes neither file, review finding F3), each rename in an order
     * a pull cannot break (mdj_replace, review finding F2). */
    const char*fp0=F[0].path[0]?F[0].path:F[1].path; size_t sl=strlen(a->stick); char tmpdir[300]; const char*td=0; int mkok=1;
    if(sl&&!strncmp(fp0,a->stick,sl)&&fp0[sl]=='/'){ snprintf(tmpdir,sizeof tmpdir,"%s/MDJ",a->stick); if(app_mdj_dir(a,tmpdir)!=0){ mkok=0; err=errno; } else td=tmpdir; }   /* sixth review stick-6: MDJ/ not made durable -> a failed try, nothing staged (the retry path below), the old files untouched */
    if(mkok) mdj_anlz_write_pair(F,d,n,&E,td,res,&err);
    int rr=app_stick_rw(a,0);
    if(rr){ if(!err) err=rr; for(int k=0;k<2;k++) if(res[k]==0||res[k]==1){ mdj_anlz_unsure(&F[k],d[k],n[k]); res[k]=1; } }   /* its sync failed: either file
                                                                                                                  * may be on the stick, and the next write takes either (F15) */
  }
  free(d[0]); free(d[1]);
  /* a file written but not known to be on the stick (1: a sync failed, a pull mid-write) is written again like a failed one —
   * either file accepted (F15) — not marked saved: the stick may have kept the file before it, and the edit was lost unless
   * another followed (the check of review findings F2, F15) */
  int w[2], c[2]; for(int k=0;k<2;k++){ w[k]=res[k]==0||res[k]==1; c[k]=r[k]<0?r[k]:res[k]<0&&res[k]!=-4?res[k]:res[k]==1; }   /* written; the error (1: not known
                                                                                                                  * to be on the stick), 0 if none of this file's */
  int ok=!c[0]&&!c[1]&&(w[0]||w[1]); const char*why=err?strerror(err):"", *chg=w[0]?(w[1]?"both":"the DAT only"):w[1]?"the EXT only":"neither file", *uns=c[0]==1||c[1]==1?", not known to be on the stick":"";
  if(ok){ pthread_mutex_lock(&a->mx); a->cues=E; a->saved_gen=gen; pthread_mutex_unlock(&a->mx); a->cue_saves++; a->cue_fail=0; fprintf(stderr,"cues: wrote %d entries (DAT %s, EXT %s)\n",E.n,res[0]==0?"ok":"absent",res[1]==0?"ok":"absent"); }
  else { a->cue_save_errors++; a->cue_fail++;
    if(a->cue_fail>=3||!a->cue_write){ int kro=!a->cue_write; a->cue_write=0; pthread_mutex_lock(&a->mx); a->saved_gen=gen; pthread_mutex_unlock(&a->mx);   /* !cue_write: the kernel
                                                                                    * made the stick read-only during this write (app_stick_rw): not retried (stick-1) */
      fprintf(stderr,"cues: write failed %d times in a row (DAT %d, EXT %d%s%s; %s written%s): cue write-back off until the stick is re-inserted\n",a->cue_fail,c[0],c[1],*why?": ":"",why,chg,uns); app_toast(a,kro?"USB READ-ONLY: CUES NOT SAVED":"USB WRITE ERROR: CUES NOT SAVED"); }
    else { int64_t back=a->cue_fail==1?3500000:13500000; char tl[48]; snprintf(tl,sizeof tl,a->cue_unload?", and the track is unloaded: not tried again":" — retry in %d s",(int)((back+1500000)/1000000));
      fprintf(stderr,"cues: write failed (DAT %d, EXT %d%s%s; %s written%s)%s\n",c[0],c[1],*why?": ":"",why,chg,uns,tl); a->cue_change_us=now+back; } }
  return ok?0:-1;
}
/* main-loop tick: debounce ~1.5 s after the last cue change, then write */
static void app_cue_tick(app_t*a,int64_t now){
  uint32_t cf[MDJ_PCM_NCUE], gen=0; int nc=-1, nb=0;                               /* (the deck read under the lock: the 1 ms reader moves the CUE point too, FINDINGS Addendum 78 §1) */
  pthread_mutex_lock(&a->mx); if(a->deck&&a->deck->cue!=a->synced_cue) nc=app_cue_frames(a,cf,&nb); if(a->deck) gen=a->deck->cue_gen; pthread_mutex_unlock(&a->mx);
  if(nc>=0) mdj_pcm_set_cues(&a->win,cf,nc,nb);
  if(gen!=a->seen_gen){ a->seen_gen=gen; a->cue_change_us=now; }
  if(gen!=a->saved_gen&&now-a->cue_change_us>1500000) app_save_cues(a,now);
}

/* ---------- track loading ---------- */
/* a beat posted to the beat thread for this deck that has not gone yet: cancelled (main loop only, the mailbox's one writer) */
static void app_pl_beat_cancel(app_t*a){ if(a->bt.due_us&&((a->pln_open&&a->pln.have_th)||(a->sim&&!a->sim_net))) mdj_plnet_beat_post(&a->pln,0,0,0); a->bt.due_us=0; a->bt.idx=INT64_MIN; }
static void app_unload(app_t*a){
  if(!a->have_track) return;
  app_pl_beat_cancel(a);                                                                    /* a beat posted for this track does not go out during the load (review note) */
  uint32_t g=0; int pend; pthread_mutex_lock(&a->mx); pend=a->deck&&(g=a->deck->cue_gen)!=a->saved_gen; pthread_mutex_unlock(&a->mx);   /* (the deck's cue count read under the
                                                                                    * lock: the 1 ms reader sets cues — but not while a track loads, FINDINGS Addendum 78 §13) */
  if(pend){ a->cue_unload=1; int sr=app_save_cues(a,now_us()); a->cue_unload=0;    /* pending cue changes go to the stick first; one
                                                                                    * still pending — the stick out, or a write that failed — is lost
                                                                                    * with the deck, and says so (a failed one did not: review F16) */
    if(sr<0){ pthread_mutex_lock(&a->mx); pend=a->deck&&(g=a->deck->cue_gen)!=a->saved_gen; pthread_mutex_unlock(&a->mx);
      if(pend) app_cue_dropped(a,g,a->stick_present?"the write failed, and the track is unloaded":"the stick is out, and the track is unloaded",
                               a->stick_present?"USB WRITE ERROR: CUES NOT SAVED":"CUES NOT SAVED: USB REMOVED"); } }
  if(a->dec_run){ a->dec_run=0; pthread_join(a->dec_th,0); __atomic_store_n(&a->dprio.tid,0,__ATOMIC_RELAXED); }   /* (no thread: no kick, mdj_decprio.h) */
  mdj_deck_t*od; pthread_mutex_lock(&a->mx); od=a->deck; a->deck=0; a->oc_gen++; pthread_mutex_unlock(&a->mx);
  if(od){ mdj_deck_free(od); free(od); }                                            /* freed after the lock: nothing allocates or frees under the deck lock
                                                                                    * (the ninth review's player-1: the audio thread waits on it, priority inherited,
                                                                                    * and a holder inside zig's spinning allocator lock stalled it 1-2 s); no other
                                                                                    * thread reaches the deck once a->deck is let go under the lock */
  a->under_total+=a->win.underruns; a->under_at_gone=0;
  mdj_pcm_free(&a->win); mdj_src_close(&a->mp3); free(a->grid.b); a->grid.b=0; a->grid.n=0; mdj_wave_free(&a->wave); a->have_track=0;
}
/* AUTO CUE (CDJ): on load, cue and park at the first sound above the AUTO CUE LEVEL (-36..-78 dB), or at the
 * first memory cue (level MEMORY; no memory cue -> -78 dB). The decoder is pumped synchronously from the
 * start of the track until the sound is found or 20 s are scanned; what it decoded stays in the window. */
#define MDJ_AUTOCUE_MAX_S 20
#define MDJ_AUTOCUE_BUDGET_US 2500000   /* the scan's wall-clock budget for a track over LINK (a local stick decodes 20 s of audio in about 1 s
                                         * and keeps the full scan: a slow stick may take longer, and never risks the watchdog) */
static void app_auto_cue(app_t*a,mdj_deck_t*dk){
  if(!a->set.auto_cue) return; uint32_t found=0; int how=0, slow=0;
  if(a->set.auto_cue_level==8&&dk->mem_n>0){ uint32_t best=0xffffffffu; for(int i=0;i<dk->mem_n;i++) if(dk->mem_in[i]<best) best=dk->mem_in[i]; if(best!=0xffffffffu){ found=best; how=1; } }
  if(!how){ static const int thr[8]={519,260,130,65,33,16,8,4}; int lvl=a->set.auto_cue_level>7?7:a->set.auto_cue_level; int t=thr[lvl];   /* 32768 * 10^(dB/20) */
    uint32_t limit=a->rate*MDJ_AUTOCUE_MAX_S; if(limit>a->total) limit=a->total; uint32_t f=0; int hit=0;
    int64_t give_up=(a->sim||!mdj_path_is_link(a->mp3_path))?0:now_us()+MDJ_AUTOCUE_BUDGET_US;  /* a remote track on the box: a wall-clock budget too (the sim stays deterministic) */
    while(!hit&&f<limit){ uint32_t avail=a->win.base+a->win.len; if(a->win.base>f) break;                  /* the window grows from frame 0 at load */
      if(give_up&&now_us()>give_up){ slow=1; break; }                                                      /* a slow source — a LINK peer at the edge of its deadlines — must not hold the main loop for the whole 20 s of audio (third review) */
      if(avail<=f){ if(!mdj_pcm_fill_step(&a->win)) break; continue; }
      for(;f<avail&&f<limit;f++){ const int16_t*s=mdj_pcm_frame(&a->win,f); int l=s[0]<0?-s[0]:s[0], r=s[1]<0?-s[1]:s[1]; if(l>=t||r>=t){ hit=1; break; } } }
    if(hit){ found=f; how=2; } }
  if(how&&found>1){ dk->cue=found; mdj_deck_seek(dk,found); }
  fprintf(stderr,"auto cue: %s at %.3f s (level %s)\n",how==1?"first memory cue":how==2?"first sound":slow?"the source is too slow to scan, staying":"nothing within 20 s, staying",(double)found/a->rate,a->set.auto_cue_level==8?"MEMORY":"dB");
}
static int app_ppm_write(const char*path,const mdj_fb_t*fb);
/* the LOADING screen (test player 6f2; Sander's decision of 2026-12-04, DECISIONS Q216: "The freeze stays, but it shows LOADING instead of a
 * stuck picture"): drawn and shown before a load's work (the MP3's frame index, the analysis files, the window: up to about 2.4 s with the main
 * loop drawing nothing), after the quick refusals. The device's screen, its hidden buffer waited for as the diagnostics' screens wait (mdj_fb.h);
 * in the sim the SHOT buffer, written as loading.ppm beside the shots */
static void app_loading(app_t*a,const char*path){ mdj_fb_t*f=a->have_fb?&a->fb:a->sim_fb; if(!f) return;
  mdj_fb_clear(f,mdj_rgb565(6,6,10)); mdj_fb_print(f,&MDJ_F_MED,(f->w-mdj_fb_textw(&MDJ_F_MED,"LOADING"))/2,f->h/2-8,"LOADING",mdj_rgb565(255,200,60),0); mdj_fb_flip(f);
  if(a->sim){ char p[300]; snprintf(p,sizeof p,"%s/loading.ppm",a->shots?a->shots:"."); fprintf(stderr,"sim: LOADING on the screen before the load of %s%s\n",path,app_ppm_write(p,f)?" (not written)":""); } }
static void app_sync_align(app_t*a);                                              /* (below: PLAY in phase with BEAT SYNC) */
static int app_load_files(app_t*a,const char*mp3,const char*dat,const char*ext,const mdj_ui_meta_t*meta){
  /* -2: refused before anything changed — the playing track stays, and the caller must leave its key and identity alone (Addendum 54 review) */
  if(mdj_src_unsupported_ext(mp3)){ fprintf(stderr,"load: %s: AAC is not supported (MP3, WAV, AIFF, FLAC are)\n",mp3); app_toast(a,"AAC NOT SUPPORTED"); return -2; }
  { uint32_t sr=mdj_src_rate_of(mp3); if(sr>MDJ_SRC_MAX_RATE){ fprintf(stderr,"load: %s: %u Hz is above the %u Hz the player plays\n",mp3,sr,(unsigned)MDJ_SRC_MAX_RATE); app_toast(a,"SAMPLE RATE NOT SUPPORTED"); return -2; } }   /* (Addendum 54) */
  app_loading(a,mp3);                                                              /* (test player 6f2, DECISIONS Q216) */
  int was=0; pthread_mutex_lock(&a->mx); if(!a->have_track||!a->deck) was=1; else if(a->deck->stut_cue&&!a->deck->clk.playing) was=2; pthread_mutex_unlock(&a->mx);   /* (test player 6h)
                                                                                    * the deck before the load: empty (1), standing on a cue point (2), else 0 */
  app_unload(a);
  { int so=mdj_src_open(&a->mp3,mp3,a->trim_mode); if(so){ fprintf(stderr,"load: cannot open %s%s\n",mp3,so==MDJ_SRC_ERR_RATE?" (sample rate above 192 kHz)":""); return -1; } }
  a->rate=a->mp3.rate; a->total=(uint32_t)a->mp3.total;
  if(mdj_pcm_init(&a->win,&a->mp3,WINDOW_S,BEHIND_S)){ mdj_src_close(&a->mp3); return -1; }
  long n; uint8_t*d;
  memset(&a->grid,0,sizeof a->grid); memset(&a->cues,0,sizeof a->cues); memset(&a->wave,0,sizeof a->wave); memset(a->anlz,0,sizeof a->anlz); int whole=1;
  int unread=0;                                                                          /* a file there but not readable (EIO, EACCES, not a file): no write-back,
                                                                                            * else the other one alone was written and the pair diverged (second review S7) */
  uint8_t*bd=0,*be=0; long nd=0,ne=0;                                                   /* both files kept for the check below */
  if(dat&&(d=slurp(dat,&n))){ mdj_grid_load(&a->grid,d,n,a->rate); mdj_cues_load(&a->cues,d,n); a->anlz[0].fp=mdj_anlz_fp(d,n); whole&=mdj_anlz_whole(d,n); bd=d; nd=n; }
  else if(dat&&slurp_err!=ENOENT&&slurp_err!=ENOTDIR){ unread++; fprintf(stderr,"cues: %s is there but cannot be read (%s)\n",dat,strerror(slurp_err)); }
  if(ext&&(d=slurp(ext,&n))){ mdj_wave_load(&a->wave,d,n); mdj_cues_load(&a->cues,d,n); a->anlz[1].fp=mdj_anlz_fp(d,n); whole&=mdj_anlz_whole(d,n); be=d; ne=n; }
  else if(ext&&slurp_err!=ENOENT&&slurp_err!=ENOTDIR){ unread++; fprintf(stderr,"cues: %s is there but cannot be read (%s)\n",ext,strerror(slurp_err)); }
  if(bd){ if(!a->wave.det) mdj_wave_load(&a->wave,bd,nd); else mdj_wave_load_mono(&a->wave,bd,nd); }   /* the .DAT's PWV3: the whole waveform when there is no colour data, otherwise the blue mode's whiteness */
  if(ext){ char x2[600]; size_t l=strlen(ext); snprintf(x2,sizeof x2,"%s",ext); if(l>4&&!strcmp(x2+l-4,".EXT")){ memcpy(x2+l-4,".2EX",4); if((d=slurp(x2,&n))){ mdj_wave_load3(&a->wave,d,n); free(d); } } }   /* 3-band waveform (rekordbox 6 .2EX) */
  a->wave.mode=a->set.wave_mode;
  snprintf(a->anlz[0].path,sizeof a->anlz[0].path,"%s",dat?dat:""); snprintf(a->anlz[1].path,sizeof a->anlz[1].path,"%s",ext?ext:""); a->saved_gen=0; a->seen_gen=0;
  if(mdj_path_is_link(mp3)){ a->anlz[0].path[0]=0; a->anlz[1].path[0]=0; }         /* a track from the other player's stick: no cue write-back (its stick is read-only to us) */
  for(int k=0;k<2;k++) if(!a->anlz[k].fp) a->anlz[k].path[0]=0;                    /* only a file read here (fingerprinted) is ever written back */
  /* each file rewritten with the list as loaded must come back byte for byte, or a write-back would change what the player does not
   * model: tags the writer always rebuilds (PCPT entries in an EXT's PCOBs, a PCO2 in a DAT), their order, bytes it does not keep.
   * The per-entry counts below missed those (second review S6); rekordbox's own files come back the same (cues_test, three tracks).
   * It may add, never change: a file with no cue tags gets the empty run appended, its PMAI length grown to match, and every byte it
   * had comes back where it was (the third review: the gate's synthetic track has no cue tags, and the whole-file compare refused it) */
  int differ=0;
  for(int k=0;k<2;k++){ uint8_t*b=k?be:bd; long bn=k?ne:nd, on=0; if(!b) continue; uint8_t*o=mdj_anlz_rewrite_cues(b,bn,&a->cues,k,&on);
    if(a->sim){ const char*e=getenv("MDJ_SIM_REWRITE_NULL"); if(o&&e&&(atoi(e)&(1<<k))){ free(o); o=0; } }   /* sixth review stick-2: simulate the rewrite's malloc failing for this file */
    if(!o){ if(mdj_anlz_whole(b,bn)){ differ++; fprintf(stderr,"cues: %s: cannot be checked: out of memory\n",k?ext:dat); } }   /* a tiling file whose rewrite returned NULL (out of memory): count it as differing, not skip the check (stick-2) */
    else if(on==bn?memcmp(o,b,(size_t)bn)!=0:on<bn||cbe32(b+8)!=(uint32_t)bn||memcmp(o,b,8)||memcmp(o+12,b+12,(size_t)bn-12)){ differ++; fprintf(stderr,"cues: %s: a write-back would change bytes the player does not model\n",k?ext:dat); }
    free(o); }
  free(bd); free(be);
  int same=a->anlz[0].path[0]&&a->anlz[1].path[0]&&!strcmp(a->anlz[0].path,a->anlz[1].path);   /* sixth review stick-5: the DAT and EXT name one file (a non-'.DAT' pdb path): a write-back would write it twice */
  if(same) fprintf(stderr,"cues: the DAT and EXT name one file (%s): no cue write-back for this track\n",a->anlz[0].path);
  int odd=0; a->cue_lossy=mdj_deck_cues_lost(&a->cues,&odd)+!whole+unread+differ+same; a->cue_damaged=odd+!whole+unread+differ+same; a->cue_other=0;
  if(a->cue_lossy&&(a->anlz[0].path[0]||a->anlz[1].path[0])) fprintf(stderr,"cues: no cue write-back for this track: the player holds its cue list only in part (%d left out%s%s), and a write would delete the rest from the stick\n",a->cue_lossy,odd?"; entries not as rekordbox writes them":"",whole?"":"; an ANLZ file has a tag that does not parse");
  a->track_remote=mdj_path_is_link(mp3); pthread_mutex_lock(&a->mx); a->load_gen++; pthread_mutex_unlock(&a->mx);   /* (LOOP ROLL reads it in the 1 ms reader, under the lock) */
  snprintf(a->mp3_path,sizeof a->mp3_path,"%s",mp3); a->mp3_reopen=0;
  mdj_deck_t*dk=calloc(1,sizeof *dk); mdj_deck_init(dk,NULL,a->total,a->rate,a->grid); dk->clk.win=(struct mdj_pcm*)&a->win;
  mdj_deck_load_cues(dk,&a->cues); dk->clk.pitch_q16=a->pitch_q16; mdj_clock_update_rate(&dk->clk);
  dk->quantize=a->set.quantize; dk->quantize_beat=a->set.quantize_beat; dk->vinyl=a->set.vinyl; mdj_master_tempo(dk,a->set.master_tempo); dk->autoloop_i=a->set.autoloop_beats_i; dk->clk.interp=a->set.interp; dk->ticks_per_rev=(uint32_t)a->km.jog_ticks;
  app_ramp_frames(a,dk);
  dk->scratch_model=a->set.scratch_model; dk->sc_window=(uint32_t)a->set.scratch_window; dk->sc_corr_us=(uint32_t)a->set.scratch_corr_ms*1000u;
  app_hotcue_colours(a,dk); a->wave.pos_left=a->set.wave_pos; a->wave.overview_half=a->set.overview_half;
  if(meta) a->meta=*meta; else { memset(&a->meta,0,sizeof a->meta); const char*b=strrchr(mp3,'/'); snprintf(a->meta.title,sizeof a->meta.title,"%s",b?b+1:mp3); if(a->grid.n) a->meta.bpm100=a->grid.b[0].bpm100; }
  a->meta.nphr=0; if(ext&&(d=slurp(ext,&n))){ int mood=0; int k=mdj_anlz_phrases(d,n,a->meta.phr,64,&mood); if(k>0){ a->meta.nphr=k; a->meta.mood=mood; } free(d); }
  a->meta.time_scale=!a->set.wave_phrase; a->meta.toast=a->toast; a->meta.toast_until_ms=a->toast_until_ms; a->meta.no_usb=!a->stick_present;
  app_auto_cue(a,dk); a->ts_start=dk->cue;                                         /* AUTO CUE: cue + position at the first sound / first memory cue (TRACK SEARCH's start) */
  int autoplay=!a->set.auto_cue&&was;                                              /* (test player 6h, DECISIONS Q253; work/cdj_pause/REPORT.md "Loads", CODE_CHECK.md §5) without
                                                                                    * AUTO CUE no cue is placed, and as the CDJ's a deck that was empty or standing on a cue point
                                                                                    * plays the new track at once (below, once its decoder runs); a deck that was paused (6g's second
                                                                                    * check's L1, DECISIONS Q244) stays paused where the load left it (the jog and SEARCH move P, CUE
                                                                                    * sets the cue), its stutter silent there (the slice before the track's start); a deck that was
                                                                                    * playing, or stood at the track's end, the same (the CDJ's not measured: as before 6h). With AUTO
                                                                                    * CUE, standing on the cue it placed (mdj_deck_init's stut_cue), as before */
  if(!a->set.auto_cue&&!autoplay) mdj_stut_here(dk);
  dk->key_sync=a->key_sync;
  uint32_t cf[MDJ_PCM_NCUE]; int nc, nb=0;
  pthread_mutex_lock(&a->mx); a->deck=dk; a->oc_gen++; mdj_sync_resync(&a->sync); mdj_sync_touch(&a->sync); app_key_sync_update(a); nc=app_cue_frames(a,cf,&nb); pthread_mutex_unlock(&a->mx);   /* BEAT SYNC catches the new track's phase; KEY SYNC its key (Addendum 53) */
  if(nc>=0) mdj_pcm_set_cues(&a->win,cf,nc,nb);                                  /* pre-roll caches: CUE point, hot cues, memory cues (their points read under the lock: the 1 ms
                                                                                    * reader may set a cue as soon as the deck is there, FINDINGS Addendum 78 §1) */
  a->have_track=1;
  if(!a->sim){ a->dec_run=1; int tr=mdj_thread_start(&a->dec_th,dec_thread,a);  /* the sim pumps the decoder itself, deterministically */
    if(tr){ a->dec_run=0; fprintf(stderr,"load: %s: the decoder thread could not start (%s), track unloaded\n",mp3,strerror(tr)); app_unload(a); app_toast(a,"CANNOT LOAD: OUT OF MEMORY"); return -1; } }   /* (it was started and never checked before Addendum 54) */
  fprintf(stderr,"loaded %s: %s %u Hz %d-bit, %.1f s, case %c, %u beats, %u wave entries, %d cues%s\n",mp3,mdj_src_name(a->mp3.kind),a->rate,a->mp3.bits,(double)a->total/a->rate,a->mp3.kase,a->grid.n,a->wave.det_n,a->cues.n,mem_str());
  if(autoplay){ pthread_mutex_lock(&a->mx); if(a->deck==dk){ mdj_play_pause(dk); app_sync_align(a); } pthread_mutex_unlock(&a->mx);   /* (test player 6h) PLAY, as the key: a synced deck in phase */
    fprintf(stderr,"load: AUTO CUE off, the deck was %s: playing at once, as the CDJ\n",was==1?"empty":"standing on a cue point"); }
  return 0;
}
/* EJECT/LOAD LOCK (CDJ): with the lock on, a playing deck does not take a new track */
static int app_load_locked(app_t*a){
  if(!a->set.load_lock||!a->deck) return 0; int playing; pthread_mutex_lock(&a->mx); playing=a->deck->clk.playing||a->deck->ramp_dir; pthread_mutex_unlock(&a->mx);
  if(playing){ app_toast(a,"LOAD LOCK: PAUSE FIRST"); return 1; } return 0;
}
static int app_load_track(app_t*a,const mdj_track_t*t,int remote){
  if(app_load_locked(a)) return 1;
  uint32_t ip_was=mdj_link_client_ip;
  if(remote){ if(!a->have_rlib||!app_ip_alive(a,a->rlib_ip)){ app_toast(a,"LINK LOST: NOT LOADED"); fprintf(stderr,"link: the player whose stick this is went silent: not loading '%s'\n",t->title); return -1; }
    mdj_link_client_ip=a->rlib_ip; }                                               /* the files come from the player whose library this is (main thread: the hook's only caller) */
  const char*root=app_root(a,remote); mdj_lib_t*L=remote?&a->rlib:&a->lib;
  char mp3[512],dat[512],ext[512]; snprintf(mp3,sizeof mp3,"%s%s",root,t->path); snprintf(dat,sizeof dat,"%s%s",root,t->anlz);
  snprintf(ext,sizeof ext,"%s",dat); size_t l=strlen(ext); if(l>4&&!strcmp(ext+l-4,".DAT")) memcpy(ext+l-4,".EXT",4);
  char key_was[sizeof a->key_raw]; snprintf(key_was,sizeof key_was,"%s",a->key_raw);   /* (restored if the file is refused: the playing track keeps its key) */
  mdj_ui_meta_t m; memset(&m,0,sizeof m); snprintf(m.title,sizeof m.title,"%s",t->title); snprintf(m.artist,sizeof m.artist,"%s",t->artist); snprintf(a->key_raw,sizeof a->key_raw,"%s",t->key); mdj_keyname_format(t->key,a->set.key_alnum,m.key,sizeof m.key); m.bpm100=t->bpm100;
  m.has_art=mdj_art_load(root,mdj_lib_artwork_path(L,t->artwork_id),0,MDJ_ART_DECK,MDJ_ART_DECK,m.art)==0;   /* album art tile for the deck screen: the 80x80 file (2.6 M instructions) — the 240x240 _m copy costs 11-18 M for no visible gain at 40x40 (Addendum 29) */
  int r=app_load_files(a,mp3,dat,ext,&m);
  if(r==-2){ snprintf(a->key_raw,sizeof a->key_raw,"%s",key_was); mdj_link_client_ip=ip_was; return r; }   /* refused (AAC, the rate): the playing track, its key, its
                                                                    * id in the beacons and CONTINUE's place stay as they were — KEY SYNC jumped 5 semitones
                                                                    * on air and a follower took MASTER before (Addendum 54 review, finding 2) */
  a->cur_track_id=r==0?t->id:0; if(r==0){ a->track_remote=remote; a->ts_mode=a->br.mode==2?2:0; a->ts_pl=a->br.playlist_id; } return r;   /* the browser's list (TRACK SEARCH's) */
}
/* play mode CONTINUE (CDJ): when the track ends, the next one in the current list is loaded and played; SINGLE: the deck stays
 * at the end. Called from the main/sim loop when the clock reports the end (a fresh load also takes AUTO CUE and the pre-rolls). */
static const mdj_track_t* app_next_track(app_t*a){
  if(!app_have_lib(a)||!a->cur_track_id||a->browse_remote!=a->track_remote) return 0; mdj_lib_t*L=app_lib(a); int n=mdj_browse_count(&a->br,L); if(a->br.mode==1) return 0;   /* (a playlist folder list has no tracks) */
  for(int i=0;i+1<n;i++){ const mdj_track_t*t=mdj_browse_track(&a->br,L,i); if(t&&t->id==a->cur_track_id) return mdj_browse_track(&a->br,L,i+1); }
  return 0;
}
static int app_track_ended(app_t*a){
  int ended=0; pthread_mutex_lock(&a->mx);
  if(a->deck&&a->win.total>2&&a->win.total<a->deck->clk.src_frames) a->deck->clk.src_frames=a->win.total;   /* the decoder found the track's real end short of what
                                                                                    * the source promised (an MP3 whose last indexed frame does not decode: cut short): the
                                                                                    * clock ends there, as at any end. Before, it held at the window's top, missed every
                                                                                    * period, and the decoder re-centred at nice -5 for as long as the deck stood there */
  if(a->deck&&a->deck->clk.ended){ a->deck->clk.ended=0; ended=1; } pthread_mutex_unlock(&a->mx);
  if(!ended) return 0;
  if(a->set.play_mode!=0){ fprintf(stderr,"end of track (play mode SINGLE)\n"); return 0; }
  const mdj_track_t*t=app_next_track(a); if(!t){ fprintf(stderr,"end of track: nothing to continue with\n"); return 0; }
  fprintf(stderr,"end of track (play mode CONTINUE): next is '%s'\n",t->title); int lock=a->set.load_lock; a->set.load_lock=0;
  pthread_mutex_lock(&a->mx); a->rd.hold=1; pthread_mutex_unlock(&a->mx);          /* the 1 ms reader acts on nothing while the track changes, as during a load a key
                                                                                    * started (its keys wait in the mailbox, the jog's counts for the new track): no cue
                                                                                    * set on the deck that is being saved and freed (FINDINGS Addendum 78 §13) */
  int r=app_load_track(a,t,a->browse_remote); a->set.load_lock=lock;
  pthread_mutex_lock(&a->mx); a->rd.hold=0; if(r==0&&a->deck) a->deck->clk.playing=1; pthread_mutex_unlock(&a->mx);
  return r==0?1:0;
}
/* TRACK SEARCH (the MDJ-900's buttons): the track before (dir < 0) or after the loaded one in the list it was loaded from, whatever
 * the browser shows since: all tracks in the library's order as it stands, or the playlist ts_pl by its entries' order from the
 * loaded track's first entry there (a track a playlist holds twice steps from its first). 0 at either end, or when that list does
 * not hold the track */
static const mdj_track_t* app_track_near(app_t*a,int dir){
  mdj_lib_t*L=a->track_remote?&a->rlib:&a->lib; uint32_t id=a->cur_track_id; if(!id||!(a->track_remote?a->have_rlib:a->have_lib)) return 0;
  if(a->ts_mode==2){ uint32_t e=0, best=0; int have=0, got=0;
    for(uint32_t i=0;i<L->nple;i++){ const mdj_plentry_t*p=&L->ple[i]; if(p->playlist_id==a->ts_pl&&p->track_id==id&&(!have||p->idx<e)){ e=p->idx; have=1; } }
    for(uint32_t i=0;have&&i<L->nple;i++){ const mdj_plentry_t*p=&L->ple[i];
      if(p->playlist_id==a->ts_pl&&(dir>0?p->idx>e&&(!got||p->idx<best):p->idx<e&&(!got||p->idx>best))){ best=p->idx; id=p->track_id; got=1; } }
    if(!got) return 0; dir=0; }                                                    /* id: the neighbour's, found below */
  for(uint32_t i=0;i<L->n;i++) if(L->t[i].id==id){ int64_t j=(int64_t)i+dir; return j>=0&&j<(int64_t)L->n?&L->t[j]:0; }
  return 0;
}
/* TRACK SEARCH (under the lock): forward the next track of that list; back the start of this one (where it loaded: its auto cue), or
 * the track before while the playhead is within 3 s of that start (a CD player's rule). A track is loaded as the browser loads one
 * (LOAD LOCK included), and plays on if the deck was playing */
static void app_track_search(app_t*a,int dir){
  mdj_deck_t*d=a->deck; if(!d) return;
  const mdj_track_t*t=dir<0&&mdj_pos(d)>=a->ts_start+3*a->rate?0:app_track_near(a,dir);
  if(!t){ if(dir<0) mdj_deck_search(d,a->ts_start); fprintf(stderr,"track search: %s\n",dir<0?"to the track's start":"no next track in its list"); return; }
  int play=d->clk.playing, mode=a->ts_mode; uint32_t pl=a->ts_pl;
  fprintf(stderr,"track search: %s '%s'\n",dir<0?"previous":"next",t->title);
  pthread_mutex_unlock(&a->mx); int r=app_load_track(a,t,a->track_remote); pthread_mutex_lock(&a->mx);
  if(r==0){ a->ts_mode=mode; a->ts_pl=pl; a->screen=SCREEN_DECK; if(play&&a->deck) a->deck->clk.playing=1; }
}

/* ---------- deck actions (called with the mutex held) ---------- */
static void act_pitch(app_t*a,uint32_t raw){ /* fader raw -> ±range % around the centre detent; the span is per unit (MDJ_KEYMAP.txt PITCH=min:centre:max) */
  int lo=a->km.pitch_min,mid=a->km.pitch_mid,hi=a->km.pitch_max; int r=(int)raw; if(r<lo) r=lo; if(r>hi) r=hi;
  int range=PITCH_RANGES[a->range_i]; int32_t full=65536*range/100; int32_t dev=r>=mid?(int32_t)((int64_t)(r-mid)*full/(hi-mid)):(int32_t)(-(int64_t)(mid-r)*full/(mid-lo));
  if(dev>-full/200&&dev<full/200) dev=0;   /* centre detent dead zone (0.5% of the range) */
  a->fader_q16=65536+dev; a->pitch_q16=mdj_sync_fader(&a->sync,a->fader_q16,app_range_q16(a));   /* BEAT SYNC parks the fader; after SYNC off it takes over again where it passes the synced pitch (Addendum 53) */
  if(a->deck){ a->deck->clk.pitch_q16=a->pitch_q16; mdj_clock_update_rate(&a->deck->clk); } }
/* the cue points to pre-roll, read from the deck (under the lock, since the 1 ms reader sets cues too: FINDINGS Addendum 78 §1), -1 without a
 * deck; the caller registers them with mdj_pcm_set_cues after the lock (it allocates a pre-roll's buffer: player-1) */
static int app_cue_frames(app_t*a,uint32_t*cf,int*nb){ mdj_deck_t*d=a->deck; if(!d) return -1; int nc=0; if(d->cue>1) cf[nc++]=d->cue; a->synced_cue=d->cue;   /* the CUE point first: a back-cue + PLAY must start instantly */
  for(int i=0;i<MDJ_HOTCUES&&nc<MDJ_PCM_NCUE;i++) if(d->hot[i]!=MDJ_NOCUE) cf[nc++]=d->hot[i];
  *nb=nc; for(int i=0;i<d->mem_n&&nc<MDJ_PCM_NCUE;i++) cf[nc++]=d->mem_in[i]; return nc; }   /* nb: the CUE point and the hot cues, whose pre-rolls keep 4 s before
                                                                                    * the point too (test player 6f, mdj_pcm_set_cues) */
static void app_setting_changed(app_t*a){ a->set.zoom_i=a->zoom_i; a->set.elapsed=a->elapsed; a->set.range_i=a->range_i; if(a->deck){ a->set.quantize=a->deck->quantize; a->set.vinyl=a->deck->vinyl; a->set.master_tempo=a->deck->master_tempo; a->set.autoloop_beats_i=a->deck->autoloop_i; } a->set.browse_sort=a->br.sort; mdj_settings_touch(&a->set,now_us()); }
/* physical HOT CUE button i (0-based) -> the cue it drives, or -1 for a button this unit does not have. Every MDJ has four
 * buttons; with hotcue_bank on they drive A-D or E-H depending on the bank (Addendum 51). npads 0 = unknown unit / plain
 * host sim: a full A-H row. */
static int app_pad_logical_b(const app_t*a,int i,int bank_on){ int np=a->npads?a->npads:8; if(i<0||i>=np) return -1; int n=(np<8&&bank_on)?a->hot_bank*np+i:i; return n<MDJ_HOTCUES?n:-1; }
static int app_pad_logical(const app_t*a,int i){ return app_pad_logical_b(a,i,a->set.hotcue_bank); }   /* (the 1 ms reader passes its copy of the setting: FINDINGS Addendum 78 §1) */
static void app_bank_toggle(app_t*a){
  if(!a->set.hotcue_bank||(a->npads?a->npads:8)>=8) return; a->hot_bank^=1;
  app_toast(a,a->hot_bank?"HOT CUES E-H":"HOT CUES A-D"); fprintf(stderr,"hot cue bank: the buttons now drive %s\n",a->hot_bank?"E-H":"A-D"); }
/* ---------- BEAT SYNC / MASTER / KEY SYNC over Pro DJ Link (Addenda 53, 55; "under the lock": the deck lock is held) ---------- */
static int64_t app_now(app_t*a){ return a->sim?a->sim_now_us:now_us(); }
static void app_set_pitch(app_t*a){ if(a->deck){ a->deck->clk.pitch_q16=a->pitch_q16; mdj_clock_update_rate(&a->deck->clk); } }
static const char* app_peer_label(app_t*a){ return a->peer_name[0]?a->peer_name:"the other player"; }
/* a device on the Pro DJ Link network by number: "player 2 (CDJ-2000nexus)" */
static const char* app_pl_label(app_t*a,uint8_t num,char*s,size_t n){ mdj_peer_t*p=mdj_sync_peer(&a->sync,num); const char*nm=p&&p->name[0]?p->name:"?";
  if(num>=1&&num<=6) snprintf(s,n,"player %u (%s)",num,nm); else snprintf(s,n,"device %u (%s)",num,nm); return s; }
static int app_pl_players(app_t*a){ int n=0; for(int i=0;i<a->sync.npeer;i++) if(!a->sync.peer[i].is_mixer) n++; return n; }
/* the role changed under a call into the sync (a status, a sync control, the housekeeping): the tempo, the screen and the log follow.
 * handover: the change was a handover we did not ask for (the master stopped and named us, or fell silent). Under the lock. */
static void app_sync_role(app_t*a,int was_m,int was_s,int handover,const char*by){
  mdj_sync_t*s=&a->sync; char lb[48];
  if(s->master&&!was_m){                                                                   /* we are master: the tempo the deck plays at stays */
    a->pitch_q16=mdj_sync_fader(s,a->fader_q16,app_range_q16(a)); app_set_pitch(a);
    app_toast(a,handover?"MASTER (HANDOVER)":"MASTER");
    fprintf(stderr,"sync: master taken%s (%s)%s\n",handover?" in a handover":"",by,s->takeover?": the tempo stays, the fader takes over where it passes through it":""); }
  else if(!s->master&&was_m){                                                              /* master went elsewhere */
    mdj_peer_t*m=mdj_sync_master_peer(s); int dropped=s->sync_dropped; s->sync_dropped=0;
    app_toast(a,s->sync?"MASTER MOVED: SYNC FOLLOWS IT":dropped?"MASTER MOVED: SYNC OFF (PLAYING)":"MASTER MOVED TO ANOTHER PLAYER");
    fprintf(stderr,"sync: master moved to %s%s\n",m?app_pl_label(a,m->num,lb,sizeof lb):"another player",s->sync?": our SYNC is on, we follow it":dropped?": two masters, we play: SYNC off rather than jump to its tempo (free at this tempo)":": SYNC off, free at this tempo"); }
  else if(was_s&&!s->sync&&!s->master){                                                    /* SYNC switched off from outside (a mixer) */
    if(!s->takeover){ a->pitch_q16=a->fader_q16; app_set_pitch(a); }
    app_toast(a,s->takeover?"SYNC OFF: MOVE THE FADER THROUGH TO TAKE OVER":"BEAT SYNC OFF"); fprintf(stderr,"sync: SYNC off (%s)\n",by); }
  else if(!was_s&&s->sync&&!s->master){ app_toast(a,"BEAT SYNC ON"); fprintf(stderr,"sync: SYNC on (%s)\n",by); }
}
static void app_sync_press(app_t*a){                        /* SYNC (under the lock) */
  mdj_sync_t*s=&a->sync; mdj_sync_press(s,app_now(a)); int np=app_pl_players(a);
  if(s->master) app_toast(a,s->sync_wanted?"SYNC ON (THIS DECK IS MASTER)":"SYNC OFF (THIS DECK IS MASTER)");
  else if(s->sync) app_toast(a,!np?"SYNC: NO PLAYER ON THE LINK":mdj_sync_master_peer(s)?"BEAT SYNC ON":"BEAT SYNC ON: ASKING FOR A MASTER");
  else { app_toast(a,s->takeover?"SYNC OFF: MOVE THE FADER THROUGH TO TAKE OVER":"BEAT SYNC OFF"); if(!s->takeover){ a->pitch_q16=a->fader_q16; app_set_pitch(a); } }
  fprintf(stderr,"sync: SYNC %s (%d player%s heard%s)\n",s->master?(s->sync_wanted?"on, kept for when we are not master":"off, kept for when we are not master"):s->sync?"ON":s->takeover?"off, fader takeover armed":"off",
          np,np==1?"":"s",s->elect_num?", asking one to be master":"");
}
static void app_master_press(app_t*a){                      /* SHIFT+SYNC = MASTER (under the lock: act_key and the sim's event handler hold it) */
  mdj_sync_t*s=&a->sync; int was=s->master; char lb[48]; mdj_sync_master_press(s,app_now(a));
  if(s->master&&!was){ a->pitch_q16=mdj_sync_fader(s,a->fader_q16,app_range_q16(a)); app_set_pitch(a); app_toast(a,"MASTER"); fprintf(stderr,"sync: MASTER: taken (nobody else had it)\n"); }   /* the master's tempo is its own fader — from a synced deck, once the fader passes the synced tempo (no lurch: Addendum 53 review finding 3) */
  else if(!s->master&&was){ app_toast(a,s->sync?"MASTER OFF: SYNC FOLLOWS":"MASTER OFF"); fprintf(stderr,"sync: MASTER: released%s\n",s->sync?" (SYNC on: we follow whoever takes it)":""); }
  else if(s->master) { app_toast(a,"MASTER: HANDING OVER"); fprintf(stderr,"sync: MASTER: pressed while handing it over to player %u: kept\n",s->mh); }
  else if(s->req_to){ char m[40]; snprintf(m,sizeof m,"MASTER: ASKING PLAYER %u",s->req_to); app_toast(a,m); fprintf(stderr,"sync: MASTER: asking %s to hand it over\n",app_pl_label(a,s->req_to,lb,sizeof lb)); }
  else if(!s->my_num){ app_toast(a,a->set.prolink?"MASTER: NO PLAYER NUMBER YET":"MASTER: PRO DJ LINK IS OFF"); fprintf(stderr,"sync: MASTER: no player number (%s): not taken\n",a->set.prolink?"the claim is not done":"prolink=0"); }   /* (master with no number: two masters once it has one) */
}
/* KEY SHIFT by hand: steps of a semitone, -12..+12; KEY SYNC off (the hand wins) */
static void app_key_shift(app_t*a,int delta){
  if(!a->deck) return; int n=a->deck->key_shift+delta; if(n<-12) n=-12; if(n>12) n=12; a->key_sync=0; a->deck->key_sync=0; mdj_key_shift_set(a->deck,n);
  char m[32]; snprintf(m,sizeof m,"KEY %+d",a->deck->key_shift); app_toast(a,a->deck->key_shift?m:"KEY 0 (ORIGINAL)"); mdj_sync_touch(&a->sync);
}
/* KEY SYNC: key_shift follows the master's sounding key (the nearest Camelot-compatible one, mdj_keyname.h) while on. The master's key comes
 * from a CDJ-3000's status or another MDJ's beacon; older CDJs do not send one, and KEY SYNC then waits. */
static void app_key_sync_update(app_t*a){
  mdj_deck_t*d=a->deck; if(!a->key_sync||!d) return; mdj_peer_t*m=mdj_sync_master_peer(&a->sync); if(!m||a->sync.master||m->key<0) return;
  int mine=mdj_keyname_index(a->key_raw); if(mine<0) return; int ms=mdj_key_transpose(m->key,m->key_shift); int want=mdj_key_sync_shift(mine,ms);
  if(want!=d->key_shift){ mdj_key_shift_set(d,want); int ki=mdj_key_transpose(mine,want); fprintf(stderr,"key sync: %s vs master %s -> %+d semitones (%s)\n",MDJ_KEYS[mine].classic,ms>=0?MDJ_KEYS[ms].classic:"?",want,ki>=0?MDJ_KEYS[ki].classic:"?"); mdj_sync_touch(&a->sync); }
}
static void app_key_sync_toggle(app_t*a){
  a->key_sync=!a->key_sync; if(a->deck) a->deck->key_sync=a->key_sync;
  if(a->key_sync){ mdj_peer_t*m=mdj_sync_master_peer(&a->sync); if(!a->deck||!a->deck->kl_ready) app_toast(a,"KEY SYNC: NO STRETCHER"); else if(!m) app_toast(a,"KEY SYNC ON (WAITING FOR A MASTER)"); else if(m->key<0) app_toast(a,"KEY SYNC ON (THE MASTER SENDS NO KEY)"); else app_toast(a,"KEY SYNC ON"); app_key_sync_update(a); }
  else { if(a->deck) mdj_key_shift_set(a->deck,0); app_toast(a,"KEY SYNC OFF"); }
  fprintf(stderr,"key sync: %s\n",a->key_sync?"on":"off"); mdj_sync_touch(&a->sync);
}
/* PLAY on a synced deck starts ON the master's beat phase (Addendum 53): the playhead moves by the phase error — under half a beat —
 * at the moment playback starts, where a skip is not heard; while playing, the tempo catch (mdj_sync_control) does the rest. Under the lock. */
static void app_sync_align(app_t*a){
  mdj_deck_t*d=a->deck; if(!a->sync.sync||a->sync.master||!d||!a->have_track||!d->grid.n||!d->clk.playing||d->ramp_dir>0||mdj_deck_held(d)) return;   /* (the sync first: the 1 ms reader's
                                                                    * PLAY, which acts only with the sync off or master, returns here having read nothing the main loop owns) */
  uint32_t pos=mdj_deck_heard_pos(d); uint16_t bpm=0; uint8_t beat=0; uint32_t ph=mdj_grid_phase_q16(&d->grid,pos,&bpm,&beat,a->rate);   /* where playback resumes (the DAC
                                                                    * still plays the paused periods: its position says nothing here), the same base the seek below starts from */
  int64_t now=app_now(a); int32_t err=mdj_sync_phase_err(&a->sync,ph,now); if(err==MDJ_SYNC_NOERR||(err<0?-err:err)<=MDJ_SYNC_DEAD_Q16) return;
  int64_t bl=mdj_beatlen_at(d,pos); int64_t sf=((int64_t)d->clk.pitch_q16*d->clk.base_q16)>>16;
  int64_t to=(int64_t)mdj_deck_heard_pos(d)-((int64_t)err*bl>>16)+((app_out_lead(a)*sf)>>16);   /* from the HEARD position (the seek resets the stretcher, so after it the clock is
                                                                    * what is heard: Addendum 53 review finding 2), and as far ahead as the master moves before our new position
                                                                    * reaches the DAC (Addendum 55 review finding 4: between two MDJs that term cancelled, against a CDJ it does not) */
  if(to<1) to=1; if(to>=(int64_t)d->clk.src_frames) return;
  mdj_deck_seek_in_phase(d,(uint32_t)to); a->sync.catching=0;   /* (a slip this PLAY started moves with it: FINDINGS Addendum 76 §3) */
  mdj_peer_t*m=mdj_sync_master_peer(&a->sync); char lb[48]; fprintf(stderr,"sync: PLAY in phase with %s: moved %+.3f beat\n",m?app_pl_label(a,m->num,lb,sizeof lb):"the master",-err/65536.0);
}

/* ---- Pro DJ Link: what we tell the network (Addendum 55) ---- */
/* the 1-based number of the beat at/before frame (0 and below: before the grid's first beat, counted back at its tempo) */
static int64_t app_grid_index(const mdj_grid_t*g,uint32_t frame,uint32_t rate){
  int i=mdj_grid_find(g,frame); if(i<0) return 0; const mdj_beat_t*b=&g->b[i]; uint32_t bl=mdj_grid_beatlen(b,rate);
  if(frame<b->frame) return bl?1-(int64_t)((b->frame-frame+bl-1)/bl):0;                  /* (i is 0 here: before the first beat) */
  if((uint32_t)i+1<g->n||!bl) return i+1; return i+1+(int64_t)((frame-b->frame)/bl); }     /* past the last anchor: extrapolated */
/* ms (at +0 %, as the protocol counts) from the beat at frame nb to the k-th beat after it; 0xffffffff past the track's end */
static uint32_t app_beat_ms(const mdj_grid_t*g,uint32_t nb,int k,uint32_t rate,uint32_t end){
  uint32_t f=nb; for(int i=0;i<k;i++){ uint32_t n=mdj_grid_next_beat(g,f,rate); if(n<=f||n>=end) return 0xffffffffu; f=n; }
  return (uint32_t)(((uint64_t)(f-nb)*1000+rate/2)/rate); }
/* our beat packet for the beat at frame nb */
static int app_pl_beat_pkt(app_t*a,const mdj_deck_t*d,uint32_t nb,uint8_t*o){
  const mdj_grid_t*g=&d->grid; uint32_t r=a->rate, end=d->clk.src_frames; mdj_pl_beat_t b; memset(&b,0,sizeof b);
  b.dev=a->sync.my_num; b.beat_in_bar=mdj_grid_beat_number(g,nb,r); int bb=b.beat_in_bar>=1&&b.beat_in_bar<=4?b.beat_in_bar:1; int kbar=5-bb;
  b.next_beat=app_beat_ms(g,nb,1,r,end); b.second_beat=app_beat_ms(g,nb,2,r,end); b.next_bar=app_beat_ms(g,nb,kbar,r,end);
  b.fourth_beat=app_beat_ms(g,nb,4,r,end); b.second_bar=app_beat_ms(g,nb,kbar+4,r,end); b.eighth_beat=app_beat_ms(g,nb,8,r,end);
  b.pitch=mdj_pl_pitch_from_q16(d->clk.pitch_q16); int i=mdj_grid_find(g,nb); b.bpm100=i>=0?g->b[i].bpm100:0;
  return mdj_pl_enc_beat(o,a->pl.name,&b); }
/* the next beat HEARD: when (our clock), its number, its packet; 0 = none (not playing forward steadily, no grid, nothing heard ahead).
 * It walks what will be heard (Addendum 55 review findings 4, 5): the output clock's stretches — the one at the DAC, then after each
 * jump already queued behind it — so a beat the playhead jumps away from before it is heard is never sent, a jump onto a beat (a hot
 * cue, a loop entered ahead of the playhead) sends that beat as the jump is heard, and after PLAY the paused periods still queued
 * are waited out. Inside an active loop the playhead wraps at its end before it reaches a grid beat at or past it, and the next beat
 * heard is the loop's first (one within 2 ms before the loop's start counts as at it); a loop with no beat in it has none; beats within
 * 2 ms of the loop's end count as wrapped. Without the output clock: from the DAC position's average at the tempo. */
#define MDJ_PL_BEAT_AHEAD_US 40000   /* posted this long before it is due at most (the main loop can be a redraw late; a pause cancels it) */
#define MDJ_PL_BEAT_HOLD_US 5000     /* a posted beat due this soon is not replaced by a later one (second review, finding 2); a pending beat the
                                      * clock's estimate moved past by at most this still goes at its time, by more it is dropped and counted
                                      * (Addendum 58 review: sent late it would kick a follower's phase, Addendum 57 §4; Addendum 56 §5) */
/* the beat heard next after the one at frame f, as the walk below finds it (in a loop, the loop's first beat after its last: the same beat
 * again in a loop of one beat or less), and the frames from f to it; -1: none */
/* the grid's beat at or before p: inside the grid its own entry (each PQTZ entry is a beat; mdj_grid_prev_beat extrapolates at the entry's
 * tempo, which puts a phantom a few frames before the next entry when rekordbox's whole-millisecond beat is longer: Addendum 58 review check) */
/* frame b (mdj_grid_prev_beat's answer) is frame 0 and no beat: before the grid's first beat it answers 0 once the beat extrapolated there
 * would lie before the track's start; 0 is a beat only where the first entry lies whole beats from it (test player 6g, DECISIONS Q200's third
 * item: playing from within 2 ms of the track's start sent a phantom "beat 0", FINDINGS Addendum 75 §17) */
static int app_no_beat0(const mdj_grid_t*g,uint32_t b,uint32_t rate){ uint32_t bl; return !b&&g->n&&(bl=mdj_grid_beatlen(&g->b[0],rate))&&g->b[0].frame%bl; }
static uint32_t app_beat_before(const mdj_grid_t*g,uint32_t p,uint32_t rate){ int64_t i=app_grid_index(g,p,rate);   /* (its number: the entry's index + 1) */
  uint32_t b=i>=1&&i<(int64_t)g->n&&p>=g->b[i-1].frame?g->b[i-1].frame:mdj_grid_prev_beat(g,p,rate); return app_no_beat0(g,b,rate)?MDJ_NOCUE:b; }   /* (none: MDJ_NOCUE) */
static int64_t app_pl_after(const mdj_deck_t*d,uint32_t f,uint32_t rate,int lp,uint32_t ls,uint32_t le,uint32_t tol,uint32_t*nb){
  if(lp&&f<ls&&ls-f<=tol) f=ls;                                                             /* (a first beat within 2 ms before the loop: heard at its start) */
  uint32_t n=mdj_grid_next_beat(&d->grid,f,rate);
  if(lp&&f>=ls&&f<le&&(int64_t)n+tol>=(int64_t)le){ uint32_t b0=mdj_grid_prev_beat(&d->grid,ls,rate); if(ls-b0>tol||app_no_beat0(&d->grid,b0,rate)) b0=mdj_grid_next_beat(&d->grid,ls,rate);
    if((int64_t)b0+tol>=(int64_t)le) return -1; *nb=b0; return (int64_t)(le-f)+(b0>ls?(int64_t)(b0-ls):0); }
  *nb=n; return n>f?(int64_t)(n-f):-1; }
/* ... and *heard: when the beat still pending (bt) is heard by the latest estimate (our clock, the trim in it, as *due), if the beat found
 * comes right after it in what is heard — the clock's estimate has passed it — from the frames between the two (review F34: not the
 * nominal beat length) and through a loop's wrap (F18), in whichever stretch it is found: with a key shift or master tempo the stretcher's
 * seams (a period more than 2 frames off the last, no jump) start stretches of their own (the check of the review's fixes: it was the
 * first stretch only, and a beat whose successor showed past a seam was cancelled uncounted); INT64_MIN otherwise */
static int app_pl_next_beat(app_t*a,mdj_deck_t*d,int64_t now,uint8_t*o,int64_t*due,int64_t*idx,int64_t*beat_us,int64_t*loop_us,int64_t*heard){   /* (under the lock) */
  *heard=INT64_MIN;
  if(!a->have_track||!d->grid.n||!d->clk.playing||d->reverse||d->ramp_dir||d->tb||mdj_deck_held(d)||d->clk.rate_q32<=0) return 0;   /* (no beat while the platter
                                                                                    * drives the track, a coast too, or a ramp or the touch's brake runs: test player 6c) */
  int64_t tempo=((int64_t)d->clk.pitch_q16*d->clk.base_q16)>>16; if(tempo<=0) return 0;   /* source frames per output frame, Q16 (a key shift's resampling is undone by the stretcher) */
  mdj_oc_seg_t sg[3]; int ns=mdj_oc_segments(&a->oc,now,MDJ_OUT_RATE,sg); int64_t trim_us=a->set.sync_trim_us;
  a->bt.fb=!ns; if(!ns){ sg[0].pos=app_dac_pos(a,d); sg[0].sf=(int32_t)tempo; sg[0].gen=a->oc_gen; sg[0].len=-1; ns=1; trim_us=0; }   /* (app_dac_pos has the trim in it; fb: no publication
                                                                    * of the output clock for 100 ms — the audio thread reads DELAY only while the clock is read (oc_on) — so the estimate
                                                                    * is the heard position less the buffer's average depth, a sawtooth of a period) */
  uint32_t end=d->clk.src_frames, tol=a->rate/500, ls=d->loop_in, le=d->loop_out;
  int lp=d->loop_active&&d->loop_out!=MDJ_NOCUE&&le>ls+tol;
  uint32_t pos=sg[0].pos; if(lp&&pos>=le) pos=ls+(pos-ls)%(le-ls);
  if(d->jump_gen!=a->bt.jump_gen){ a->bt.idx=INT64_MIN; a->bt.jump_gen=d->jump_gen; }   /* a jump: the beat heard next is new whatever its number (a loop's wrap: see the posting) */
  a->bt.pos=pos;
  int64_t t=0;                                                                              /* output frames from now to the stretch's start */
  for(int k=0;k<ns;k++){ const mdj_oc_seg_t*s=&sg[k]; int64_t ahead=-1; uint32_t nb=0;
    if(s->gen==a->oc_gen&&s->sf>0){ uint32_t p=s->pos; if(lp&&p>=le) p=ls+(p-ls)%(le-ls);
      if(k>0){ uint32_t b=app_beat_before(&d->grid,p,a->rate); if(b!=MDJ_NOCUE&&p-b<=tol){ nb=b; ahead=0; } }   /* a jump onto a beat: heard as the jump is */
      if(ahead<0){ nb=mdj_grid_next_beat(&d->grid,p,a->rate);
        if(lp&&p<le&&(int64_t)nb+tol>=(int64_t)le){ uint32_t b0=mdj_grid_prev_beat(&d->grid,ls,a->rate); if(ls-b0>tol||app_no_beat0(&d->grid,b0,a->rate)) b0=mdj_grid_next_beat(&d->grid,ls,a->rate);
          if((int64_t)b0+tol<(int64_t)le){ ahead=(int64_t)(le-p)+(b0>ls?(int64_t)(b0-ls):0); nb=b0; } }   /* the loop wraps first: its first beat */
        else if(nb>p&&nb<end) ahead=(int64_t)nb-p; } }
    if(ahead>=0&&ahead<=(int64_t)1<<30){ int64_t outf=(ahead<<16)/s->sf;
      if(s->len<0||outf<s->len){ t+=outf; *due=now+t*1000000ll/MDJ_OUT_RATE+trim_us; *idx=app_grid_index(&d->grid,nb,a->rate);   /* (no 64-bit overflow: the old product did above 140,737,488 frames, 53 minutes — review note) */
        *beat_us=((((int64_t)mdj_beatlen_at(d,nb))<<16)/s->sf)*1000000ll/MDJ_OUT_RATE; *loop_us=lp?((((int64_t)(le-ls))<<16)/s->sf)*1000000ll/MDJ_OUT_RATE:0;
        if(a->bt.due_us&&a->bt.idx!=INT64_MIN&&a->bt.gen==a->load_gen){ uint32_t sb=0; int64_t df=app_pl_after(d,a->bt.pframe,a->rate,lp,ls,le,tol,&sb);   /* (no jump or load since it was posted) */
          if(df>=0&&sb==nb){ *heard=now+(t-((df<<16)/s->sf))*1000000ll/MDJ_OUT_RATE+trim_us; a->bt.hseg=k;
            if(!k&&(d->master_tempo||d->key_shift)&&d->kl_ready&&(s->sf>tempo+tempo/16||s->sf<tempo-tempo/16)) a->bt.hseg=-1; } }   /* stretch 0
             * at a rate 1/16 or more off the tempo, with the stretcher in the render path: a seam's transient period has reached the DAC
             * (third review rest-2). Only then: a jog nudge or a fader step not yet at the DAC is off the tempo too, and a stall's beat
             * judged that way was sent as late as the stall (fourth review player4-1). With the stretcher on, a tempo step re-seams it,
             * and a stall at that moment cannot be told from the transient: that beat is kept */
        a->bt.frame=nb; return app_pl_beat_pkt(a,d,nb,o); } }
    if(s->len<0) return 0;                                                                  /* nothing heard in the last stretch */
    t+=s->len; }                                                                            /* holding, another deck, or the beat is not reached before the next jump */
  return 0; }
/* our status (the CDJ-2000nexus layout, mdj_pl_enc_status), from the deck and the sync. Under the lock. */
static void app_pl_status_fill(app_t*a,mdj_pl_status_t*st){
  memset(st,0,sizeof *st); mdj_deck_t*d=a->deck; int ht=a->have_track&&d!=0; st->dev=a->sync.my_num;
  int moving=ht&&(d->clk.playing||d->ramp_dir>0)&&!d->clk.ended;
  if(ht){ st->track_dev=a->sync.my_num; if(a->track_remote){ mdj_link_peer_t*lp=mdj_link_peer(&a->link,a->rlib_ip,0); if(lp&&lp->num) st->track_dev=lp->num; }   /* a track from another MDJ's stick: that player's */
    st->track_slot=3; st->track_type=1; st->rekordbox_id=a->cur_track_id; }
  st->activity=0;                                                                  /* (always 0 in the 0x11c status: mdj_prolink.h) */
  st->play_state=!ht?0:d->clk.ended?0x11:moving?(d->cue_held?7:d->loop_active?4:3):(mdj_pos(d)==d->cue?6:5);
  st->flags=(uint8_t)((moving?MDJ_PL_F_PLAY:0)|mdj_sync_flags(&a->sync)|(a->pl_onair?MDJ_PL_F_ONAIR:0));
  st->p2=moving?MDJ_PL_P2_MOVING:MDJ_PL_P2_STOPPED; st->p3=!ht?0:(moving&&!d->reverse)?(d->vinyl?9:0x0d):1;
  uint32_t pw=mdj_pl_pitch_from_q16(ht?d->clk.pitch_q16:a->pitch_q16); st->pitch1=st->pitch3=pw; st->pitch2=st->pitch4=moving&&!d->reverse?pw:0;   /* 2 and 4: the motion (0 when stopped), as a CDJ sends them */
  st->mv=ht?0x8000:0x7fff; st->bpm100=0xffff; st->beat=0xffffffffu; st->cue=0x1ff;
  if(ht&&d->grid.n){ uint32_t pos=app_dac_pos(a,d); uint16_t bpm=0; uint8_t bb=0; mdj_grid_phase_q16(&d->grid,pos,&bpm,&bb,a->rate); st->bpm100=bpm?bpm:0xffff;
    int64_t bi=app_grid_index(&d->grid,pos,a->rate); st->beat=bi>0?(uint32_t)bi:0; st->beat_in_bar=bi>0?mdj_grid_beat_number(&d->grid,pos,a->rate):0; }
  else if(ht&&a->meta.bpm100) st->bpm100=(uint16_t)(a->meta.bpm100>0xfffe?0xfffe:a->meta.bpm100);
  st->mm=a->sync.master?(st->bpm100!=0xffff?1:2):0; st->mh=a->sync.mh; st->sync_n=a->sync.sync_n;
  memcpy(st->firmware,"A.55",4); st->packet=++a->pl_packet;
  st->usb_in=0;                                                                             /* nothing is offered to CDJs' LINK menus (no dbserver yet) */
}
/* our MDJ beacon (the LINK port): what Pro DJ Link does not carry. Returns a signature of its content (a change sends one at once). Under the lock. */
static uint32_t app_fill_beacon(app_t*a,mdj_beacon_t*b){
  memset(b,0,sizeof *b); mdj_deck_t*d=a->deck; b->id=a->link.my_id; b->num=a->sync.my_num; b->serving=(uint8_t)(a->link_serving&&a->stick_present); b->has_track=(uint8_t)(a->have_track&&d); b->key=-1;
  if(b->has_track){ b->track_id=a->cur_track_id?a->cur_track_id:(0x80000000u|a->load_gen); b->key=(int8_t)mdj_keyname_index(a->key_raw); b->key_shift=(int8_t)d->key_shift; }
  snprintf(b->name,sizeof b->name,"%s",a->link.name[0]?a->link.name:a->sim?"MDJ sim":"MDJ");
  return ((uint32_t)b->num|((uint32_t)b->serving<<8)|((uint32_t)b->has_track<<9)|((uint32_t)(uint8_t)b->key<<10)|((uint32_t)(uint8_t)b->key_shift<<18))^(b->track_id*2654435761u);
}
/* the player at `ip` (an MDJ, from its beacons) has been heard within the peer timeout (a load from one that went silent — cable out, unit
 * off — would hold the main loop on a 2-s connect timeout per file: refused instead). The sim's loopback peer is always there. */
static int app_ip_alive(app_t*a,uint32_t ip){ if(!ip) return 0; if(a->sim_link) return 1; mdj_link_peer_t*p=mdj_link_peer(&a->link,ip,0); return p&&app_now(a)-p->seen_us<=MDJ_SYNC_PEER_TIMEOUT_US; }

/* ---- Pro DJ Link: what comes in (Addendum 55) ---- */
static void app_sync_ctl_log(app_t*a){ mdj_sync_t*s=&a->sync; fprintf(stderr,"sync: after the sync control: SYNC %s, %s\n",(s->master?s->sync_wanted:s->sync)?"on":"off",s->master?"master":s->req_to?"asking for master":"not master"); }
/* a status (a CDJ's, a mixer's, another MDJ's; or the sim's player): into the sync. Under the lock. */
static void app_pl_status_in(app_t*a,const mdj_pl_status_t*st,uint32_t ip,const char*name,int64_t now){
  mdj_sync_t*s=&a->sync; if(!st->dev||st->dev==s->my_num) return; int was_m=s->master,was_s=s->sync,ho=s->handovers,known=mdj_sync_peer(s,st->dev)!=0; char lb[48];
  mdj_sync_status_rx(s,st,ip,name,now);
  if(!known&&mdj_sync_peer(s,st->dev)) fprintf(stderr,"prolink: %s at %u.%u.%u.%u%s\n",app_pl_label(a,st->dev,lb,sizeof lb),ip>>24,(ip>>16)&255,(ip>>8)&255,ip&255,st->is_mixer?": a mixer":"");
  char by[48]; snprintf(by,sizeof by,"handoff with player %u",st->dev); app_sync_role(a,was_m,was_s,s->handovers!=ho,by);
}
/* one decoded datagram from the network */
static void app_pl_msg(app_t*a,const mdj_pl_msg_t*m,int64_t t_us,int64_t now){
  if(m->port==MDJ_PL_PORT_ANN){ mdj_pl_rx_ann(&a->pl,m,now); return; }                     /* (the claim and the device table: main loop only) */
  pthread_mutex_lock(&a->mx); mdj_sync_t*s=&a->sync; int was_m=s->master,was_s=s->sync,ho=s->handovers; char lb[48];
  if(m->port==MDJ_PL_PORT_STATUS){ if(m->kind==MDJ_PL_CDJSTAT||m->kind==MDJ_PL_MIXSTAT) app_pl_status_in(a,&m->st,m->src_ip,m->name,now); }
  else switch(m->kind){
    case MDJ_PL_BEAT: { int32_t dl=0; mdj_link_peer_t*lp=mdj_link_peer(&a->link,m->src_ip,0); if(lp&&lp->have_delay) dl=lp->delay_us;   /* another MDJ: its measured one-way delay */
      mdj_sync_beat_rx(s,m->beat.dev,mdj_pl_eff_bpm100(m->beat.bpm100,m->beat.pitch),m->beat.beat_in_bar,t_us-dl); break; }
    case MDJ_PL_MREQ: if(s->master&&m->dev&&m->dev!=s->my_num){ mdj_sync_req_rx(s,m->dev,now); fprintf(stderr,"sync: %s asks for master: handing it over\n",app_pl_label(a,m->dev,lb,sizeof lb)); } break;
    case MDJ_PL_MRESP: if(s->req_to&&m->dev==s->req_to){ mdj_sync_resp_rx(s,m->dev,m->yield); fprintf(stderr,"sync: %s %s\n",app_pl_label(a,m->dev,lb,sizeof lb),m->yield?"yields master":"keeps master"); } break;
    case MDJ_PL_SYNCCTL: if(m->cmd==MDJ_PL_SYNC_ON||m->cmd==MDJ_PL_SYNC_OFF||m->cmd==MDJ_PL_SYNC_MASTER){ fprintf(stderr,"sync: sync control from %s: %s\n",app_pl_label(a,m->dev,lb,sizeof lb),m->cmd==MDJ_PL_SYNC_ON?"SYNC on":m->cmd==MDJ_PL_SYNC_OFF?"SYNC off":"become master");
        mdj_sync_ctl_rx(s,m->cmd,now); app_sync_role(a,was_m,was_s,s->handovers!=ho,"sync control"); app_sync_ctl_log(a); } break;
    case MDJ_PL_ONAIR: if(s->my_num>=1&&s->my_num<=m->nch){ uint8_t on=m->on[s->my_num-1]?1:0; if(on!=a->pl_onair){ a->pl_onair=on; s->changed=1; } } break;   /* the mixer's channel for our number */
  }
  pthread_mutex_unlock(&a->mx); }
/* once a minute, when it moved (Addendum 75): how often the decoder was short of 4 s ahead or 7 s behind (test player 6d) and ran at its raised priority
 * (mdj_decprio.h), and how many of the BROWSE knob's counts went against the turn and were dropped (mdj_rotary.h), since the start */
static const char*const MDJ_RULE_TEXT[4]={"rule U: 1 s ahead, 7 s behind only under REV or SEARCH back","rule A: 4 s ahead, 7 s behind","rule B: 4 s ahead, 2 s behind, 7 s while the platter moves back","rule N: 2 s ahead, 2 s behind"};
static void app_minute_log(app_t*a){
  uint32_t ds=__atomic_load_n(&a->dprio.stretches,__ATOMIC_RELAXED); int rl=a->urg_rule;   /* (test player 6f: the rule in force named, DECISIONS Q203) */
  if(ds!=a->dprio_logged||rl!=a->rule_logged){ a->dprio_logged=ds; a->rule_logged=rl; fprintf(stderr,"decoder: short of its margins (%s) %u time%s since the start: at nice %d until refilled (nice %d otherwise)\n",MDJ_RULE_TEXT[rl],ds,ds==1?"":"s",MDJ_DEC_NICE_URGENT,MDJ_DEC_NICE_BG); }
  struct { uint32_t reads, gaps2, gaps5, gap_max, read_errs, counts, iv_min, iv_max, iv_n, feeds, feeds_touch, tl_edges, tl_pulses3, fast, slow, lost, skips, kept, pf, ps; uint64_t iv_sum; int fifo_err; } r;
  pthread_mutex_lock(&a->mx); mdj_rot_t rot=a->rot; const mdj_rd_t*q=&a->rd;   /* (the reader's: read under the lock) */
  r.reads=q->reads; r.gaps2=q->gaps2; r.gaps5=q->gaps5; r.gap_max=q->gap_max; r.read_errs=q->read_errs; r.counts=q->counts; r.iv_min=q->iv_min; r.iv_max=q->iv_max; r.iv_n=q->iv_n; r.iv_sum=q->iv_sum;
  r.feeds=q->feeds; r.feeds_touch=q->feeds_touch; r.tl_edges=q->tl_edges; r.tl_pulses3=q->tl_pulses3; r.fast=q->fast; r.slow=q->slow; r.lost=q->lost; r.skips=q->skips; r.kept=q->kept; r.fifo_err=q->fifo_err; r.pf=q->pace_fast; r.ps=q->pace_slow;
  a->rd.gaps2=a->rd.gaps5=a->rd.gap_max=0; pthread_mutex_unlock(&a->mx);
  if(rot.dropped!=a->rot_logged){ a->rot_logged=rot.dropped; fprintf(stderr,"browse: %u count%s against the turn dropped since the start, in %u read%s (the knob's false counts)\n",rot.dropped,rot.dropped==1?"":"s",rot.drops,rot.drops==1?"":"s"); }
  /* the 1 ms reader (FINDINGS Addendum 78 §1): its reads in the last minute and their gaps; since the start: the reads with a jog count and
   * how far apart those come while the platter turns (the driver's sample, ~6 ms), the touch line's changes and its three-read pulses, the
   * keys acted on at once and through the main loop, the mailbox's losses */
  { uint32_t n=r.reads-a->rd_logged[0], sk=r.skips-a->rd_logged[1], kp=r.kept-a->rd_logged[2], pf=r.pf-a->rd_pace_logged[0], ps=r.ps-a->rd_pace_logged[1]; a->rd_logged[0]=r.reads; a->rd_logged[1]=r.skips; a->rd_logged[2]=r.kept;
    a->rd_pace_logged[0]=r.pf; a->rd_pace_logged[1]=r.ps; char fi[48];
    if(!a->rd_thread) snprintf(fi,sizeof fi,"read by the main loop"); else if(r.fifo_err) snprintf(fi,sizeof fi,"SCHED_FIFO %d refused (%d)",MDJ_RD_PRIO,r.fifo_err); else snprintf(fi,sizeof fi,"SCHED_FIFO %d",MDJ_RD_PRIO);
    fprintf(stderr,"reader: %u reads in the last minute (%s; periods: %u of 1 ms, %u of the slow pace, DECISIONS Q160), %u more than 2 ms after the one before, %u more than 5 ms, the longest gap %u us; %u periods skipped with the deck lock busy, "
            "%u of them with a record read and kept for the next (DECISIONS Q157); %u read errors; "
            "the jog: a count in %u reads since the start, every %u us on average while it turned (%u-%u us, %u intervals), fed %u times (%u at a touch change); "
            "the touch line: %u changes, %u three-read pulses; keys: %u at once, %u through the main loop; the mailbox lost %u\n",
            n,fi,pf,ps,r.gaps2,r.gaps5,r.gap_max,sk+kp,kp,r.read_errs,r.counts,r.iv_n?(unsigned)(r.iv_sum/r.iv_n):0u,r.iv_min,r.iv_max,r.iv_n,r.feeds,r.feeds_touch,r.tl_edges,r.tl_pulses3,r.fast,r.slow,r.lost); } }
/* why our beats were late or dropped (FINDINGS Addendum 60: 8 of 20 later than 2 ms, 20 superseded, alone on the network): the beat
 * thread's lateness, how late its waits woke and how long it then read the clock (mdj_plnet.h), its scheduling as the kernel reports
 * it, and how many posts were timed without the output clock; with our datagrams from another of our addresses (dropped); and since
 * Addendum 75 how its waits ended, since the start: by a post, at their time, early or failed (with the last error), which tells
 * whether it slept (the third test player's ppoll failed at once on every call, and the thread never did) */
static void app_beat_diag(app_t*a,const char*pfx){ mdj_plnet_t*n=&a->pln; int pol=-1,pri=0,ni=0, sr=mdj_plnet_sched(n,&pol,&pri,&ni); uint32_t wn=MDJ_PLNET_GET(n->wake_n), bs=MDJ_PLNET_GET(n->beats_sent);
  static const char*const pn[]={"SCHED_OTHER","SCHED_FIFO","SCHED_RR","SCHED_BATCH","policy 4","SCHED_IDLE"}; char sc[48]="scheduling not read";
  if(!sr) snprintf(sc,sizeof sc,"%s priority %d, nice %d",pol>=0&&pol<=5?pn[pol]:"policy ?",pri,ni);
  fprintf(stderr,"%sbeat thread: sent by lateness <= 0.5/1/2/5/> 5 ms: %u/%u/%u/%u/%u, %u seen only past their time; %u waits woke %u us after the spin's start on average, at most %u; "
          "the clock read in a loop %u us on average, at most %u (spin %d us); %s; %u of %u posts timed without the output clock; %u datagrams of ours from another of our addresses; "
          "its waits ended: %u by a post, %u at their time, %u early, %u failed%s%s%s\n",pfx,
          MDJ_PLNET_GET(n->lat_hist[0]),MDJ_PLNET_GET(n->lat_hist[1]),MDJ_PLNET_GET(n->lat_hist[2]),MDJ_PLNET_GET(n->lat_hist[3]),MDJ_PLNET_GET(n->lat_hist[4]),MDJ_PLNET_GET(n->seen_late),
          wn,wn?MDJ_PLNET_GET(n->wake_sum_us)/wn:0,MDJ_PLNET_GET(n->wake_max_us),bs?MDJ_PLNET_GET(n->spin_sum_us)/bs:0,MDJ_PLNET_GET(n->spin_max_us),MDJ_PLNET_GET(n->spin_us),
          sc,a->bt.posted_fb,a->bt.posted,a->pl_own_other,MDJ_PLNET_GET(n->w_post),MDJ_PLNET_GET(n->w_timeout),MDJ_PLNET_GET(n->w_early),MDJ_PLNET_GET(n->w_failed),
          MDJ_PLNET_GET(n->w_failed)?" (the last: ":"",MDJ_PLNET_GET(n->w_failed)?strerror((int)MDJ_PLNET_GET(n->w_errno)):"",MDJ_PLNET_GET(n->w_failed)?")":""); }
/* the sockets, the claim of our number, and everything that arrived (device). Main loop, without the lock. */
static void app_pl_net(app_t*a,int64_t now){
  if(!a->set.prolink||(a->sim&&!a->sim_net)) return;
  if(!a->pln_open){ if(now<a->pln_retry_us) return; a->pln_retry_us=now+5000000;
    if(mdj_plnet_open(&a->pln,MDJ_PL_PORT_ANN,MDJ_PL_PORT_ANN)!=0){ if(!a->pln_failed++) fprintf(stderr,"prolink: ports %d-%d: %s (retried every 5 s; BEAT SYNC needs them)\n",MDJ_PL_PORT_ANN,MDJ_PL_PORT_STATUS,strerror(errno)); return; }
    a->pln_open=1; int bt=mdj_plnet_start_beats(&a->pln);
    fprintf(stderr,"prolink: ports %d-%d open; timer resolution %lld ns%s%s\n",MDJ_PL_PORT_ANN,MDJ_PL_PORT_STATUS,(long long)a->pln.res_ns,a->pln.spin_us?" (coarse: beat sends read the clock for the last tick)":"",bt?": NO BEAT THREAD, our beats are not sent":""); }
  if(a->link.my_ip&&a->link.have_mac&&(a->pl.ip!=a->link.my_ip||a->pl.state==MDJ_PL_ST_OFF)){   /* the LINK port has an address (or a new one): claim a number */
    { const char*un=a->unit_type?strchr(mdj_unit_name(a->unit_type),'='):0; snprintf(a->pl.name,sizeof a->pl.name,"%.20s",un?un+1:"MDJ"); }   /* "MDJ-1000": what CDJs show (the codename's marketing half) */
    a->pl.want=a->set.player_number;
    mdj_pl_start(&a->pl,a->link.my_ip,a->link.mac,now); a->pl_state_was=-1;
    fprintf(stderr,"prolink: %u.%u.%u.%u: announcing \"%s\", claiming %s\n",a->pl.ip>>24,(a->pl.ip>>16)&255,(a->pl.ip>>8)&255,a->pl.ip&255,a->pl.name,a->pl.want?"the player number setting's":"the lowest free player number"); }
  { uint32_t bc=a->link.bcast?a->link.bcast:0xffffffffu; if(MDJ_PLNET_GET(a->pln.bcast)!=bc) MDJ_PLNET_SET(a->pln.bcast,bc); }   /* (the beat thread reads it) */
  _Static_assert(sizeof a->pl.own==sizeof a->link.own,"the box's addresses: one list");
  memcpy(a->pl.own,a->link.own,sizeof a->pl.own); a->pl.nown=a->link.nown;                   /* (a datagram from any of them is ours: mdj_pl_own) */
  uint8_t buf[MDJ_PL_MAXPKT]; mdj_pl_msg_t m; struct pollfd pf[3]; for(int k=0;k<3;k++){ pf[k].fd=a->pln.fd[k]; pf[k].events=POLLIN; pf[k].revents=0; }
  if(poll(pf,3,0)>0) for(int k=0;k<3;k++) if(pf[k].revents&POLLIN) for(int i=0;i<32;i++){ uint32_t ip=0; int64_t t=now; int n=mdj_plnet_rx(&a->pln,k,buf,sizeof buf,&ip,&t); if(n<=0) break;   /* (one poll for the three: the main loop runs every 2 ms) */
    if(mdj_pl_parse(buf,n,MDJ_PL_PORT_ANN+k,ip,&m)!=0) a->pl_bad++;
    else if(!mdj_pl_own(&a->pl,&m)) app_pl_msg(a,&m,t,now);
    else if(ip!=a->pl.ip) a->pl_own_other++; }                                              /* ours, from another of our addresses (Addendum 60): counted, never a device */
  if(a->pl.state!=MDJ_PL_ST_OFF){ mdj_pl_tick(&a->pl,now);
    for(int i=0;i<a->pl.nout;i++) mdj_plnet_send(&a->pln,a->pl.out[i].port-MDJ_PL_PORT_ANN,a->pl.out[i].ip,a->pl.out[i].d,a->pl.out[i].len); mdj_pl_take(&a->pl); }
  if(a->pl.state!=a->pl_state_was){ a->pl_state_was=a->pl.state;
    if(a->pl.state==MDJ_PL_ST_DONE) fprintf(stderr,"prolink: we are player %u (%d other device%s on the network)\n",a->pl.num,a->pl.ndev,a->pl.ndev==1?"":"s");
    else if(a->pl.state==MDJ_PL_ST_NOFREE) fprintf(stderr,"prolink: players 1-4 are all taken: no number, no BEAT SYNC (trying again every 10 s)\n");
    else if(a->pl.state==MDJ_PL_ST_MIXWAIT) fprintf(stderr,"prolink: a mixer's channel is assigning our number\n"); }
  if(now-a->pl_log_us>60000000&&a->pl.state==MDJ_PL_ST_DONE){ a->pl_log_us=now;   /* once a minute: what the network looked like */
    fprintf(stderr,"prolink: player %u: %d device%s, rx %u tx %u (%u failed), %u unparsed, %u without a kernel time; beats sent %u, late (> 2 ms) %u, dropped %u, latest %u us; superseded unsent %u, held %u\n",a->pl.num,a->pl.ndev,a->pl.ndev==1?"":"s",a->pln.rx,a->pln.tx,a->pln.tx_fail,a->pl_bad,a->pln.ts_missing,
      MDJ_PLNET_GET(a->pln.beats_sent),MDJ_PLNET_GET(a->pln.beats_late),MDJ_PLNET_GET(a->pln.beats_dropped),MDJ_PLNET_GET(a->pln.late_max_us),a->bt.superseded,a->bt.held);
    app_beat_diag(a,"prolink: "); }
}

/* ---- the sim's Pro DJ Link player (Addendum 55): player 2 "PEER CDJ" (3 if we are 2) — what a CDJ does as far as the sync goes: its
 * status every 200 ms, a beat at each of its beats (the time is the beat's, as a kernel receive stamp would be), the handoff answers.
 * The script sets its track, tempo and buttons (PEER, PEERREQ, PEERCTL, PEERSYNC, PEERGONE). Under the lock. ---- */
#define SIM_PEER_IP 0x0a000002u
static void app_sim_peer_status(app_t*a,int64_t now){
  mdj_pl_status_t st; memset(&st,0,sizeof st); int ht=a->sp.bpm100>0; st.dev=a->sp.num;
  if(ht){ st.track_dev=a->sp.num; st.track_slot=3; st.track_type=1; st.rekordbox_id=777; }
  st.play_state=!ht?0:a->sp.playing?3:5; st.flags=(uint8_t)((ht&&a->sp.playing?MDJ_PL_F_PLAY:0)|(a->sp.master?MDJ_PL_F_MASTER:0)|(a->sp.sync?MDJ_PL_F_SYNC:0));
  st.pitch1=st.pitch2=st.pitch3=st.pitch4=0x100000; st.bpm100=ht?(uint16_t)a->sp.bpm100:0xffff; st.mm=a->sp.master?(ht?1:2):0; st.mh=a->sp.mh; st.sync_n=a->sp.sync_n;
  if(a->sp.key>=0){ st.has_key=1; st.key=a->sp.key; st.key_shift=a->sp.key_shift; }
  a->sp.status_us=now; app_pl_status_in(a,&st,SIM_PEER_IP,"PEER CDJ",now); }
static void app_sim_peer_step(app_t*a,int64_t now){
  if(!a->sp.alive) return; mdj_sync_t*s=&a->sync; uint8_t me=s->my_num; mdj_deck_t*d=a->deck; int we_play=d&&a->have_track&&(d->clk.playing||d->ramp_dir);
  if(a->sp.master&&a->sp.mh==me&&s->master){ a->sp.master=0; a->sp.mh=0xff; a->sp.sync_n=s->sync_n+1; a->sp.status_us=0; fprintf(stderr,"sim: peer: player %u asserted master: it lets go\n",me); }
  else if(a->sp.master&&a->sp.mh==0xff&&(!a->sp.playing||!a->sp.bpm100)&&s->sync&&!s->master&&we_play){ a->sp.mh=me; a->sp.mh_us=now; a->sp.status_us=0; fprintf(stderr,"sim: peer: stopped while player %u syncs and plays: names it in its handoff field\n",me); }
  else if(!a->sp.master&&s->master&&s->mh==a->sp.num){ a->sp.master=1; a->sp.mh=0xff; a->sp.status_us=0; fprintf(stderr,"sim: peer: player %u names it: it asserts master\n",me); }
  else if(a->sp.master&&s->master&&s->mh==0xff&&a->sp.mh==0xff&&a->sp.num>me){ a->sp.master=0; a->sp.status_us=0; fprintf(stderr,"sim: peer: two masters: the lower number keeps it, it lets go\n"); }
  if(a->sp.master&&a->sp.mh!=0xff&&now-a->sp.mh_us>MDJ_SYNC_REQ_TIMEOUT_US){ a->sp.mh=0xff; a->sp.status_us=0; }   /* a handoff not taken */
  if(!a->sp.status_us||now-a->sp.status_us>=MDJ_SYNC_STATUS_US) app_sim_peer_status(a,now);
  if(a->sp.playing&&a->sp.grid&&a->sp.bpm100&&now>=a->sp.origin_us){ int64_t bl=6000000000ll/a->sp.bpm100, k=(now-a->sp.origin_us)/bl;
    if(k!=a->sp.beat_k){ a->sp.beat_k=k; mdj_sync_beat_rx(s,a->sp.num,a->sp.bpm100,(uint8_t)(k%4+1),a->sp.origin_us+k*bl); } } }
/* what our sync sends to the sim's player (instead of the network) */
static void app_sim_peer_act(app_t*a,const mdj_sync_act_t*x,int64_t now){
  if(!a->sp.alive||x->to!=a->sp.num) return; mdj_sync_t*s=&a->sync;
  if(x->kind==MDJ_SYNC_ACT_REQ){ if(a->sp.master){ a->sp.mh=s->my_num; a->sp.mh_us=now; a->sp.status_us=0; mdj_sync_resp_rx(s,a->sp.num,1); fprintf(stderr,"sim: peer: asked for master: yields it and names player %u\n",s->my_num); }
    else { mdj_sync_resp_rx(s,a->sp.num,0); fprintf(stderr,"sim: peer: asked for master, which it does not have\n"); } }
  else if(x->kind==MDJ_SYNC_ACT_YIELD) fprintf(stderr,"sim: peer: player %u yields master to it\n",s->my_num);
  else if(x->kind==MDJ_SYNC_ACT_CTL){ if(x->cmd==MDJ_PL_SYNC_MASTER){ if(a->sp.bpm100&&!a->sp.master){ a->sp.master=1; a->sp.mh=0xff; a->sp.status_us=0; } fprintf(stderr,"sim: peer: asked to become master: %s\n",a->sp.master?"it is":"no track, it cannot"); }
    else { a->sp.sync=x->cmd==MDJ_PL_SYNC_ON; a->sp.status_us=0; } }
}

/* the sim's beat thread (no network): the post in the mailbox taken once it is due, by the thread's own claim (mdj_plnet_take), its beat
 * logged "sent" — so the player's posts and what they answer are the device's (review F17). t: the time it runs at */
static void app_sim_beat_take(app_t*a,int64_t t){   /* (one thread: the mailbox read as it stands) */
  mdj_plnet_t*n=&a->pln; uint32_t s=MDJ_PLNET_GET(n->seq), len=MDJ_PLNET_GET(n->m_len); int64_t due=(int64_t)(((uint64_t)MDJ_PLNET_GET(n->m_due_hi)<<32)|MDJ_PLNET_GET(n->m_due_lo));
  if(s==a->bt.sdone||(len&&due>t)) return;
  a->bt.sdone=s; if(len&&due&&mdj_plnet_take(n,s)&&getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: beat %lld sent (due %lld us)\n",(long long)a->bt.sidx,(long long)due); }
/* a post to the beat thread: 1 when the post it replaces had been taken (mdj_plnet_beat_post). The sim: its thread runs at once after it,
 * POSTLATE later (the post landing that late after the decision) */
static int app_beat_post(app_t*a,const uint8_t*pkt,int len,int64_t due,int64_t idx,int64_t tn){
  int r=mdj_plnet_beat_post(&a->pln,pkt,len,due); if(a->sim&&!a->sim_net){ if(len>0) a->bt.sidx=idx; app_sim_beat_take(a,tn+a->sim_postlate); } return r; }
/* once per input poll (device) / per block (sim), WITHOUT the lock held: the network in, the claim, the controller, the network out */
static void app_sync_step(app_t*a,int64_t now){
  if(a->link_open){ mdj_beacon_t b; int32_t dl=0; int n=0;                                 /* the MDJ beacons: the extras of another MDJ */
    while(n++<32&&mdj_link_rx(&a->link,&b,&dl,now)){ if(b.num){ pthread_mutex_lock(&a->mx); mdj_sync_extra_rx(&a->sync,b.num,b.key,b.key_shift); pthread_mutex_unlock(&a->mx); } }
    mdj_link_tick(&a->link,now); }
  app_pl_net(a,now);
  pthread_mutex_lock(&a->mx);
  mdj_sync_t*s=&a->sync; mdj_deck_t*dk=a->deck; char lb[48];
  a->oc_on=s->sync||(a->set.prolink&&a->pl.ndev>0);                                        /* who reads the output clock: the controller; our status and beats,
                                                                                                 which matter once another device is heard (none: Addendum 54's ALSA use) */
  int simpeer=a->sim&&!a->sim_net;                                                           /* the sim's own player 2 (no network) */
  uint8_t num=simpeer?(uint8_t)(a->set.player_number?a->set.player_number:1):(a->set.prolink&&a->pl.state==MDJ_PL_ST_DONE)?a->pl.num:0;
  if(num!=s->my_num){ if(s->my_num&&s->master){ s->master=0; s->mh=0xff; s->changed=1; app_toast(a,"MASTER OFF: PLAYER NUMBER LOST"); }   /* (a number lost to a conflict takes the role with it) */
    if(s->my_num&&!simpeer) fprintf(stderr,"prolink: our player number %u is %s\n",s->my_num,num?"replaced":a->pl.state==MDJ_PL_ST_HELLO?"given up: our address changed, claiming one again":"gone (another device claims it): claiming again");   /* (only
                                                                                                 * mdj_pl_start, on a new address, goes back to the announcement) */
    s->my_num=num;
    if(simpeer) fprintf(stderr,"sim: Pro DJ Link player %u (no network in the sim; the PEER events are player %u)\n",num,num==2?3:2); }
  if(simpeer){ a->sp.num=num==2?3:2; app_sim_peer_step(a,now); }
  int playing=dk&&a->have_track&&(dk->clk.playing||dk->ramp_dir); int was_m=s->master,was_s=s->sync,ho=s->handovers;
  mdj_sync_tick(s,playing,a->have_track&&dk!=0,now);
  app_sync_role(a,was_m,was_s,s->handovers!=ho,"the master fell silent");
  /* the MDJ a LINK browse goes to (Addendum 53: files only come from MDJs): one that serves its stick — the master if it is one, else the
   * one we already talk to (two others would swap every second), else the most recently heard. Files come from the player whose library
   * is on screen (rlib_ip), whatever this picks meanwhile. */
  { mdj_link_peer_t*pe=0; mdj_peer_t*m=mdj_sync_master_peer(s);
    for(int i=0;i<a->link.npeers;i++){ mdj_link_peer_t*p=&a->link.peers[i]; if(!p->serving||now-p->seen_us>MDJ_SYNC_PEER_TIMEOUT_US) continue;
      if(m&&p->num&&p->num==m->num){ pe=p; break; }
      if(!pe||(p->ip==a->peer_ip&&pe->ip!=a->peer_ip)||(pe->ip!=a->peer_ip&&p->seen_us>pe->seen_us)) pe=p; }
    if(pe){ if(a->peer_ip!=pe->ip) fprintf(stderr,"link: MDJ %s at %u.%u.%u.%u%s\n",pe->name,pe->ip>>24,(pe->ip>>16)&255,(pe->ip>>8)&255,pe->ip&255,pe->num?"":" (not on Pro DJ Link)");
      a->peer_ip=pe->ip; snprintf(a->peer_name,sizeof a->peer_name,"%s",pe->name); a->peer_seen_us=pe->seen_us; }   /* its last beacon: "gone" 3 s after it */
    else if(a->peer_ip&&!a->sim_link&&now-a->peer_seen_us>MDJ_SYNC_PEER_TIMEOUT_US){ fprintf(stderr,"link: %s is gone\n",app_peer_label(a)); if(a->track_remote&&!a->browse_remote) app_toast(a,"LINK LOST"); a->peer_ip=0; }
    if(a->browse_remote&&!app_ip_alive(a,a->rlib_ip)){ fprintf(stderr,"link: the player whose stick we browse is gone: back to our own\n"); app_toast(a,"LINK LOST"); app_link_leave(a); }
    mdj_link_client_ip=a->browse_remote?a->rlib_ip:a->peer_ip; }                     /* the browser's artwork comes from the library's owner */
  /* the controller: our grid at the playhead -> the pitch */
  if(dk&&a->have_track&&dk->grid.n&&s->sync&&!s->master){ uint32_t pos=app_dac_pos(a,dk); uint16_t bpm=0; uint8_t beat=0; uint32_t ph=mdj_grid_phase_q16(&dk->grid,pos,&bpm,&beat,a->rate);
    if(mdj_sync_control(s,bpm,ph,playing,now,app_range_q16(a))&&dk->clk.pitch_q16!=s->pitch_q16){ a->pitch_q16=s->pitch_q16; dk->clk.pitch_q16=a->pitch_q16; mdj_clock_update_rate(&dk->clk); } }
  app_key_sync_update(a);
  if(s->sync&&!s->master&&now-a->sync_log_us>5000000&&mdj_sync_master_peer(s)){ mdj_peer_t*m=mdj_sync_master_peer(s); a->sync_log_us=now;
    fprintf(stderr,"sync: following %s at %u.%02u bpm: pitch %+.2f%%, phase %+.3f beat%s%s\n",app_pl_label(a,m->num,lb,sizeof lb),m->bpm100/100,m->bpm100%100,(s->pitch_q16-65536)/655.36,s->err_q16/65536.0,s->locked?" (locked)":s->catching?" (catching)":"",s->out_of_range?" OUT OF RANGE":""); }
  /* what goes out: the sync's requests and answers, our status (every 200 ms and on a change), our next beat, the MDJ beacon */
  mdj_sync_act_t act[8]; uint32_t act_ip[8]; int nact=0; if(s->my_num){ for(int i=0;i<s->nact;i++){ mdj_peer_t*p=mdj_sync_peer(s,s->act[i].to); act[nact]=s->act[i]; act_ip[nact]=p?p->ip:0; nact++; } }
  mdj_sync_take_acts(s);
  if(simpeer){ for(int i=0;i<nact;i++) app_sim_peer_act(a,&act[i],now); nact=0; }
  int st_due=s->my_num&&mdj_sync_tx_due(s,now); mdj_pl_status_t st; if(st_due) app_pl_status_fill(a,&st);
  uint8_t bpkt[MDJ_PLNET_BEATMAX]; int64_t bdue=0, bidx=0, bbeat=0, bloop=0, bheard=INT64_MIN; int blen=0, bpost=0, bcancel=0;
  int superseded=0, held=0, unheard=0; int64_t ridx=0, ago=0, jump=0;                       /* a pending beat the clock's estimate has passed (Addendum 58) */
  int rep=0, simbox=a->sim&&!a->sim_net;                                                     /* rep: a post of the pending beat again (-1: not made, it had gone); simbox:
                                                                                                 * the sim's mailbox, its beat thread stood in for (app_sim_beat_take) */
  int64_t tn=simbox?now+a->sim_slow:now_us();                                               /* the clock read again for the beat (review F17: the pass can be
                                                                                                 * ms past its start — the keys, the stick, the network reads; the sim: SLOWPASS) */
  if(simbox) app_sim_beat_take(a,now+a->sim_slow);                                          /* (what the sim's thread sent meanwhile) */
  if(s->my_num&&dk) blen=app_pl_next_beat(a,dk,tn,bpkt,&bdue,&bidx,&bbeat,&bloop,&bheard);
  int64_t pass_was=tn-a->bt.pass_us, post_was=tn-a->bt.post_us; a->bt.pass_us=tn;          /* (for a superseded beat's line: its post's age, the pass before) */
  { int pend=a->bt.due_us>tn;                                                                /* a beat posted that has not gone yet */
    int same=bidx==a->bt.idx&&a->load_gen==a->bt.gen;                                       /* the beat last posted (its occurrence, or a loop's next one) */
    int64_t nw=(bloop&&bloop<bbeat?bloop:bbeat)/2;                                          /* half a beat — half the loop, in one shorter than a beat */
    int near=same&&bdue>=a->bt.due_us-nw&&bdue<=a->bt.due_us+nw;                           /* ... its occurrence: the same beat, its time moved (the tempo),
                                                                                                 not a short loop's next wrap (second review, check of the fixes) */
    int hold=pend&&a->bt.due_us-tn<=MDJ_PL_BEAT_HOLD_US&&a->bt.idx!=INT64_MIN&&a->bt.gen==a->load_gen;   /* about to go, and no jump or load since it was posted
                                    * (a jump resets bt.idx): the next beat, or a loop's next wrap, that the clock already shows instead — the pending one heard
                                    * a fraction of a millisecond early by the latest estimate — waits for it; it was cancelled (second review, finding 2) */
    /* the pending beat passed: the clock now shows the beat right after it (the next, or a loop's first after its wrap: app_pl_next_beat).
     * The latest estimate says when it is heard (bheard, the trim in it as in every due time) and how far it moved since it was posted
     * (Addendum 58 review F4, F5, F18; Addendum 56 §5, where it was lost uncounted):
     *   - not heard yet (a sync_trim_us puts what is heard that much after the DAC: the walk passes a beat that long before it is heard):
     *     it goes at its time — never at once (it went out up to the trim early), never replaced or dropped (it was lost);
     *   - heard, the estimate moved by at most MDJ_PL_BEAT_HOLD_US (its jitter): it goes at its time, counted as held;
     *   - moved by more (a stall's catch-up: its estimate is still moving, and sent then the beat went out as late as the stall): dropped
     *     and counted, unless the thread had already taken it (mdj_plnet_beat_post says so: never counted then).
     * A move of more than its occurrence's window (half a beat, or half the loop) is a loop changed under it, not a move: as below. */
    if(pend&&blen&&!near&&bheard!=INT64_MIN){ jump=a->bt.due_us-bheard; ago=tn-bheard;
      if(jump<=a->bt.pnw&&jump>=-a->bt.pnw){ ridx=a->bt.idx;
        if(ago<0||a->bt.hseg!=0){ unheard=-1; if(!(a->bt.held_this&1)){ a->bt.held_this|=1; unheard=1; } }   /* (held_this: 1 said not heard yet, 2 counted as held; -1: said already).
                                    * A successor found past a stretcher seam (hseg>0: a key shift or master tempo change) gives a heard time at that
                                    * stretch's transient rate, which the frames before the seam did not play at: not judged, it goes at its time (S2);
                                    * so does one found in stretch 0 once that transient period is at the DAC (hseg<0: the third review, rest-2) */
        else if(jump<=MDJ_PL_BEAT_HOLD_US){ held=-1; if(!(a->bt.held_this&2)){ a->bt.held_this|=2; held=1; a->bt.held++; } }
        else superseded=1; } }
    if(superseded) bcancel=1;                                                                /* dropped (not held to its stale time); the next is posted when near */
    else if(held||unheard){}                                                                 /* it goes at its time */
    else if(!blen){ if(pend) bcancel=1; }                                                    /* stopped, reversed, no number: a wrong beat is worse than none */
    else if(hold&&!near){}
    else if(bdue-tn<=MDJ_PL_BEAT_AHEAD_US&&bdue>tn-5000){
      if(pend){ if(!same||bdue>a->bt.due_us+1000||bdue<a->bt.due_us-1000) bpost=1; }     /* another beat now comes first (a jump), or this one moved (the tempo): it replaces it */
      else if(!same||bdue-a->bt.last_due>=(!bloop?bbeat*3/4:bbeat-bloop/2>bbeat/2?bbeat-bloop/2:bbeat/2)) bpost=1; }   /* a new beat; the same one again: in a loop
                                                                    * at the wrap nearest a beat on — each wrap of a loop of a beat or more, of a shorter one the wrap a whole beat on, so a
                                                                    * follower sees beats a beat apart (review finding 5; it was the first wrap 3/4 of a beat on, 3/4 of a beat apart in a
                                                                    * 1/4-beat loop: second review) — and never within half a beat (the one just sent, still a hair ahead by the latest
                                                                    * estimate, in a loop of 2 beats or more: the check of those fixes); outside a loop 3/4 of a beat on, as before */
    else if(pend&&!same) bcancel=1;                                                          /* the pending one is not the next any more (a jump back) */
    if(bpost){ rep=pend&&near; a->bt.idx=bidx; a->bt.gen=a->load_gen; a->bt.due_us=bdue; a->bt.last_due=bdue; a->bt.posted++; a->bt.posted_fb+=a->bt.fb; a->bt.post_us=tn; a->bt.pframe=a->bt.frame; a->bt.pnw=nw; a->bt.held_this=0; }
    if(bcancel) a->bt.due_us=0; }
  mdj_beacon_t bc; uint32_t sig=0; int bc_due=0; if(a->link_open&&a->link.my_id){ sig=app_fill_beacon(a,&bc); bc_due=now>=a->bc_due_us||sig!=a->bc_sig; }
  pthread_mutex_unlock(&a->mx);
  if((a->pln_open&&a->pln.have_th)||simbox){                                                /* the thread may have taken the pending beat since the decision (review F17;
                                                                                                 * the sim: POSTLATE): a beat posted again is cancelled first and posted again only
                                                                                                 * if it had not gone (it would go twice); one superseded is not counted then (-1) */
    if(simbox&&a->sim_postlate) app_sim_beat_take(a,tn+a->sim_postlate);
    if(bpost&&rep){ if(app_beat_post(a,0,0,0,0,tn)){ a->bt.due_us=0; rep=-1; } else app_beat_post(a,bpkt,blen,bdue,bidx,tn); }
    else if(bpost) app_beat_post(a,bpkt,blen,bdue,bidx,tn);
    else if(bcancel&&app_beat_post(a,0,0,0,0,tn)&&superseded) superseded=-1; }
  a->sim_postlate=a->sim_slow=0;
  if(superseded>0){ if(a->bt.held_this&2) a->bt.held--; a->bt.superseded++; fprintf(stderr,"%sbeat %lld superseded unsent: the clock jumped %lld us past it (dropped, counted: %u)\n",a->sim?"sim: ":"prolink: ",(long long)ridx,(long long)jump,a->bt.superseded);
    fprintf(stderr,"%ssuperseded beat %lld: last posted %lld us before this pass, the pass before %lld us before; timed by %s\n",a->sim?"sim: ":"prolink: ",(long long)ridx,(long long)post_was,(long long)pass_was,
            a->bt.fb?"the buffer's average depth (no output clock)":"the output clock"); }   /* (why: FINDINGS Addendum 60's 20 of 20) */
  else if(superseded<0) fprintf(stderr,"%sbeat %lld had gone when the clock jumped %lld us past it: not counted\n",a->sim?"sim: ":"prolink: ",(long long)ridx,(long long)jump);
  if(a->sim&&(held>0||unheard>0)&&getenv("MDJ_SIM_TRACE")){
    if(held>0) fprintf(stderr,"sim: beat %lld held: the clock moved %lld us past it, heard %lld us ago by the latest estimate, stretch %d: it goes at its time (held: %u)\n",(long long)ridx,(long long)jump,(long long)ago,a->bt.hseg,a->bt.held);
    else if(ago<0) fprintf(stderr,"sim: beat %lld not heard yet (in %lld us by the latest estimate, moved %lld us, stretch %d): it goes at its time\n",(long long)ridx,(long long)-ago,(long long)jump,a->bt.hseg);
    else fprintf(stderr,"sim: beat %lld not judged: its successor is heard past a seam of the output clock or at the stretcher's transient rate (heard %lld us ago by it, moved %lld us, stretch %d%s): it goes at its time\n",(long long)ridx,(long long)ago,(long long)jump,a->bt.hseg,a->bt.hseg<0?", stretch 0's rate off the tempo":""); }
  if(a->sim&&bpost&&rep<0&&getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: beat %lld had gone: not posted again\n",(long long)bidx);
  else if(a->sim&&bpost&&getenv("MDJ_SIM_TRACE")){ mdj_pl_msg_t m; if(mdj_pl_parse(bpkt,blen,MDJ_PL_PORT_BEAT,0,&m)==0) fprintf(stderr,"sim: beat %lld (%u/4) due %lld us, next %u ms, bpm %u.%02u, pitch %+.2f%%, frame %u\n",(long long)bidx,m.beat.beat_in_bar,(long long)bdue,m.beat.next_beat,m.beat.bpm100/100,m.beat.bpm100%100,(mdj_pl_pitch_to_q16(m.beat.pitch)-65536)/655.36,a->bt.frame); }
  if(simpeer){                                                                               /* no network: our status is checked against itself */
    if(st_due){ uint8_t o[MDJ_PL_STATUS_LEN]; mdj_pl_msg_t m; int n=mdj_pl_enc_status(o,"MDJ sim",&st); if(mdj_pl_parse(o,n,MDJ_PL_PORT_STATUS,0,&m)!=0||m.st.dev!=st.dev||m.st.flags!=(uint8_t)(0x84|(st.flags&0x7a))||m.st.mh!=st.mh||m.st.sync_n!=st.sync_n||m.st.beat!=st.beat) fprintf(stderr,"sim: OUR STATUS DID NOT DECODE TO ITSELF\n"); }
    return; }
  for(int i=0;i<nact;i++){ uint8_t o[64]; int len=0; const mdj_sync_act_t*x=&act[i];
    if(x->kind==MDJ_SYNC_ACT_REQ) len=mdj_pl_enc_master_req(o,a->pl.name,a->sync.my_num); else if(x->kind==MDJ_SYNC_ACT_YIELD) len=mdj_pl_enc_master_resp(o,a->pl.name,a->sync.my_num,1); else if(x->kind==MDJ_SYNC_ACT_CTL) len=mdj_pl_enc_sync_ctl(o,a->pl.name,a->sync.my_num,x->cmd);
    if(len&&act_ip[i]&&a->pln_open) mdj_plnet_send(&a->pln,1,act_ip[i],o,len); }
  if(st_due&&a->pln_open){ uint8_t o[MDJ_PL_STATUS_LEN]; int len=mdj_pl_enc_status(o,a->pl.name,&st);
    for(int i=0;i<a->pl.ndev;i++) if(a->pl.dev[i].ip&&a->pl.dev[i].ip!=a->pl.ip) mdj_plnet_send(&a->pln,2,a->pl.dev[i].ip,o,len); }   /* unicast to every device, as a CDJ does */
  if(bc_due){ a->bc_due_us=now+1000000; a->bc_sig=sig; mdj_link_tx_beacon(&a->link,&bc); }
}

/* transport events the latency probe times (Addendum 51): stamped under the lock when the key goes down */
static int app_key_is_transport(int k){ if(k>=K_AUTO_LOOP_2&&k<=K_LOOP_ROLL) return 1; switch(k){ case K_PLAY: case K_CUE: case K_HOT1: case K_HOT2: case K_HOT3: case K_HOT4: case K_HOT5: case K_HOT6: case K_HOT7: case K_HOT8:
  case K_LOOP_IN: case K_LOOP_OUT: case K_RELOOP: case K_LOOP_HALF: case K_LOOP_DOUBLE: case K_AUTOLOOP: case K_CALL_PREV: case K_CALL_NEXT: case K_DIR_REVERSE: case K_BEAT_LOOP: case K_BEAT_JUMP_BACK: case K_BEAT_JUMP_FWD:
  case K_SEARCH_BACK: case K_SEARCH_FWD: return 1; default: return 0; } }
/* the waveform's two colourings, RGB and 3-band: SHIFT+ZOOM, the MDJ-900's SHIFT+REV (WAVE), the sim's WAVE */
static void app_wave_toggle(app_t*a){ a->set.wave_mode=!a->set.wave_mode; a->wave.mode=a->set.wave_mode; app_setting_changed(a); }
/* act_key's two callers (FINDINGS Addendum 78 §1): the main loop, from the reader's mailbox, and the reader itself for a deck-only key
 * (app_key_deck_only), both under the deck lock. A change of the cue points registers the pre-rolls through the main loop, after its
 * pass over the mailbox and outside the lock (mdj_pcm_set_cues allocates: never in the reader, and no longer under the lock); the
 * beat jump's size is the reader's copy of the setting when the reader acts (it never reads the settings the main loop writes) */
static void app_cues_changed(app_t*a){ a->rd.cues_dirty=1; }
static int app_beatjump(const app_t*a){ return a->rd_ctx?a->rd.beatjump:a->set.beatjump; }
static const int8_t AUTO_LOOP_BEATS[8]={2,4,8,16,-8,-4,-2,1};                    /* K_AUTO_LOOP_2 .. K_AUTO_LOOP_1 (mdj_auto_loop: -n = 1/n beat) */
#ifndef MDJ_ACT_HOOK
#define MDJ_ACT_HOOK(a,key,down,shift) ((void)0)                                  /* tests/rdmain_test.c sees each key acted on, and on which thread (never defined in a build of the player) */
#endif
static void act_key(app_t*a,int key,int down,int shift){
  MDJ_ACT_HOOK(a,key,down,shift);
  if(key==K_AUTO_CUE){ if(down){ a->set.auto_cue=!a->set.auto_cue; mdj_settings_touch(&a->set,now_us()); app_toast(a,a->set.auto_cue?"AUTO CUE ON":"AUTO CUE OFF"); } return; }   /* the MDJ-900's SHIFT+KEYLOCK:
                                                                                    * the setting for the next load, a track loaded or not */
  mdj_deck_t*d=a->deck; if(!d) return;
  /* AUTO LOOP 2/4/8/16 and, with SHIFT, 1/8, 1/4, 1/2 and 1 beat (the MDJ-900's buttons): a loop of that many beats from here, its
   * in-point on the beat with quantize on (mdj_auto_loop, as AUTOLOOP and BEAT_LOOP do); the same button again, while the loop it set
   * runs (its in-point where it put it), exits it, as on a CDJ */
  if(key>=K_AUTO_LOOP_2&&key<=K_AUTO_LOOP_1){ if(down){ if(d->loop_active&&a->al_key==key&&d->loop_in==a->al_in) mdj_loop_exit(d);
      else { mdj_auto_loop(d,AUTO_LOOP_BEATS[key-K_AUTO_LOOP_2]); a->al_key=key; a->al_in=d->loop_in; } } return; }
  switch(key){
    case K_PLAY: if(down){ int was=d->clk.playing; mdj_play_pause(d); if(!was&&d->clk.playing) app_sync_align(a); } break;   /* a synced deck starts in phase (Addendum 53) */
    case K_CUE: if(down) mdj_cue_press(d); else mdj_cue_release(d); break;
    case K_HOT1: case K_HOT2: case K_HOT3: case K_HOT4: case K_HOT5: case K_HOT6: case K_HOT7: case K_HOT8:
      { int n=key-K_HOT1; if(n<0||n>=MDJ_HOTCUES) break;   /* the LOGICAL cue (A-H): the physical button went through app_pad_logical */
        if(down){ int was=d->hot[n]!=MDJ_NOCUE; mdj_hot_press(d,n,shift); if(was!=(d->hot[n]!=MDJ_NOCUE)) app_cues_changed(a); } else mdj_hot_release(d,n); } break;
    case K_LOOP_IN: if(down) mdj_loop_in(d); break;
    case K_LOOP_OUT: if(down) mdj_loop_out(d); break;
    case K_RELOOP: if(down) mdj_reloop(d); break;   /* looping: exit; not looping: jump to the stored loop and loop it */
    case K_LOOP_HALF: if(down) mdj_loop_halve(d); break;
    case K_LOOP_DOUBLE: if(down) mdj_loop_double(d); break;
    case K_AUTOLOOP: if(down){ if(d->loop_active) mdj_loop_exit(d); else mdj_auto_loop(d,4); } break;
    case K_CALL_PREV: if(down) mdj_mem_call(d,-1); break;
    case K_CALL_NEXT: if(down) mdj_mem_call(d,+1); break;
    case K_SLIP: if(down) mdj_slip_set(d,!d->slip); break;
    case K_QUANTIZE: if(down){ d->quantize=!d->quantize; app_setting_changed(a); } break;
    case K_MASTER_TEMPO: if(down){ if(shift) app_key_sync_toggle(a); else { int on=!d->master_tempo; mdj_master_tempo(d,on); app_setting_changed(a);   /* SHIFT+MASTER TEMPO = KEY SYNC */
        fprintf(stderr,"keylock: MASTER TEMPO %s\n",d->master_tempo?"on":on?"stays off: the stretcher could not be set up":"off"); } } break;   /* logged (Addendum 75: a session's record shows it) */
    case K_SYNC: if(down){ if(shift) app_master_press(a); else app_sync_press(a); } break;                                   /* BEAT SYNC; SHIFT+SYNC = MASTER */
    case K_MASTER: if(down) app_master_press(a); break;
    case K_KEY_SYNC: if(down) app_key_sync_toggle(a); break;
    case K_KEY_UP: if(down) app_key_shift(a,+1); break;
    case K_KEY_DOWN: if(down) app_key_shift(a,-1); break;
    case K_VINYL: if(down){ mdj_vinyl_set(d,!d->vinyl); app_setting_changed(a); } break;   /* (ends a coast and VINYL's ramps: 6c's follow-up) */
    case K_ZOOM: if(down){ if(shift) app_wave_toggle(a); else { a->zoom_i=(a->zoom_i+1)%MDJ_ZOOM_N; app_setting_changed(a); } } break;   /* SHIFT+ZOOM = RGB / 3-band waveform */
    case K_WAVE: if(down) app_wave_toggle(a); break;
    case K_SEARCH_BACK: case K_SEARCH_FWD: mdj_search(d,down?(key==K_SEARCH_FWD?1:-1):0); break;                /* the MDJ-900's SEARCH: 4x while held; on a paused deck a
                                                                                    * step at the press, the scan from 300 ms held (mdj_deck.h, FINDINGS Addendum 76 §4) */
    case K_PITCH_BEND_DOWN: case K_PITCH_BEND_UP: d->bend_q16=down?(key==K_PITCH_BEND_UP?MDJ_BEND_Q16:-MDJ_BEND_Q16):0; break;   /* PITCH BEND: 4 % while held */
    /* LOOP ROLL (the MDJ-900's SHIFT+RELOOP): while held, a loop of the BEAT LOOP size (mdj_beat_loop's) with slip on — turned on for
     * the roll when it was off — so that letting go lands where the track would have been; only while playing */
    case K_LOOP_ROLL: if(down){ if(!a->roll&&d->clk.playing&&!d->slip_paused){ a->roll=1+!d->slip; a->roll_gen=a->load_gen; if(!d->slip) mdj_slip_set(d,1);
          int q=MDJ_LOOP_SIZES_Q[d->autoloop_i]; mdj_auto_loop(d,q>=4?q/4:-(4/q)); } }
      else if(a->roll){ if(a->roll_gen==a->load_gen){ mdj_loop_exit(d); if(a->roll==2) mdj_slip_set(d,0); } a->roll=0; } break;
    case K_TIME_MODE: if(down){ a->elapsed=!a->elapsed; app_setting_changed(a); } break;
    case K_TEMPO_RANGE: if(down){ a->range_i=(a->range_i+1)%4; act_pitch(a,a->in.pitch); app_setting_changed(a);   /* the range on the screen, as the other toggles (test player C) */
        char t[24]; snprintf(t,sizeof t,"TEMPO RANGE \xC2\xB1%d%%",PITCH_RANGES[a->range_i]); app_toast(a,t); } break;
    case K_DIR_REVERSE: if(down) mdj_reverse(d,!d->reverse); break;                       /* a switch (Addendum 75, as Gemini's manual has it): one press backwards, the
                                                                                    * next forwards (slip reverse with slip on: that press lands where the track would have been) */
    case K_BEAT_LOOP: if(down) mdj_beat_loop(d); break;
    case K_LOOP_SIZE_DOWN: if(down){ if(shift) app_key_shift(a,-1); else { mdj_beat_loop_size(d,-1); app_setting_changed(a); } } break;   /* SHIFT+LOOP SIZE -/+ = KEY SHIFT down/up */
    case K_LOOP_SIZE_UP: if(down){ if(shift) app_key_shift(a,+1); else { mdj_beat_loop_size(d,+1); app_setting_changed(a); } } break;
    case K_BEAT_JUMP_BACK: if(down){ int b=BEATJUMP_BEATS[app_beatjump(a)&7]; mdj_beat_jump(d,shift?-4*b:-b); } break;   /* BEAT JUMP size from the settings, SHIFT = 4x */
    case K_BEAT_JUMP_FWD: if(down){ int b=BEATJUMP_BEATS[app_beatjump(a)&7]; mdj_beat_jump(d,shift?4*b:b); } break;
    case K_MEMORY: if(down){ if(shift) mdj_mem_delete(d); else mdj_mem_store(d); app_cues_changed(a); } break;   /* MEMORY / SHIFT+MEMORY = DELETE */
    case K_DELETE: if(down){ mdj_mem_delete(d); app_cues_changed(a); } break;
    default: break;
  }
}

/* ---------- audio thread ---------- */
/* the audio thread never prints (release A59, FINDINGS Addendum 82 §3; test player 6c's report, Addendum 80 §6): stdio's lock has no priority
 * inheritance, so a lower thread inside a print could hold it up. Its lines, and mdj_audio.h's when it makes them, go into g_aulog
 * (mdj_aulog.h: formatted there, no lock, no allocation, no system call), and the main loop writes them to stderr (app_au_take, once a pass
 * and at the exit); any other thread's print as before. The audio thread names itself (g_au_self) before its first line. */
static mdj_aulog_t g_aulog; static pthread_t g_au_self; static int g_au_self_set;
__attribute__((format(printf,1,2))) static void app_au_say(const char*fmt,...){ va_list ap; va_start(ap,fmt);
  if(__atomic_load_n(&g_au_self_set,__ATOMIC_ACQUIRE)&&pthread_equal(pthread_self(),g_au_self)) mdj_aulog_vput(&g_aulog,fmt,ap); else vfprintf(stderr,fmt,ap);
  va_end(ap); }
static void app_au_take(void){ mdj_aulog_take(&g_aulog,stderr); }
/* a crash: the crash handler, after the mute, writes out the lines the main loop has not taken (release A59: the independent check's
 * finding 7 on the round's first step, FINDINGS Addendum 82 §19; before, up to a pass of them was lost) */
static void app_au_crash(void){ mdj_aulog_crash(&g_aulog,2);
  uint32_t n=g_ml_n; for(const char*b=g_ml_buf;n&&n<=sizeof g_ml_buf;){ ssize_t w=write(2,b,n); if(w<=0) break; b+=w; n-=(uint32_t)w; } }   /* (test player 6g) and the lines
                                                                                    * said under the deck lock not written yet: write(2) alone, as the ring's */
static void app_crash_install(mdj_out_t*o){ mdj_crash_flush=app_au_crash; mdj_out_crash_mute_install(o); }
#define MDJ_AUDIO_SAY(...) app_au_say(__VA_ARGS__)
#include "mdj_audio.h"
static mdj_alsa_t g_alsa; static mdj_mirror_t g_mirror={.fd=-1}; static char g_pcm2[64]; static char g_pcm[64];   /* fd -1: a mirror that was never opened must not be fd 0 (stdin) to the write/rewind/close helpers */
/* the stock app's HP power-up, 180 ms into the settle signal: amp on, hold-to-ground released (Addendum 38) */
static void audio_hp_on(void*arg){ app_t*a=arg; if(a->have_out){ mdj_out_hp_power(&a->out,1); mdj_out_hp_hold_gnd(&a->out,0); } }
#define MDJ_AUDIO_MAXP 2048
/* Addendum 51. ONE period is rendered under the deck lock, then written; the blocking write paces the thread and keeps
 * the buffer full, so an event reaches the DAC after audio_periods x audio_period frames (23 ms at the 4 x 256 default).
 * With audio_rewind on, an absolute jump (deck->jump_gen moved: hot cue, cue, memory call, reloop, beat jump, search)
 * first gives back everything queued beyond a margin — 1.5 periods, or (periods-2) periods once the self-tuning has
 * grown the buffer (a buffer that had to grow keeps most of its slack over a jump; review finding 2) — so the jump is
 * heard after the margin instead. The slip return is NOT rewound (mdj_slip_exit does not bump jump_gen): the shadow
 * clock runs in rendered time, and dropping queued audio would land it early by the dropped amount.
 * Earlier builds rendered ~90 ms ahead into a ring on top of the buffer, which the UI's redraws under the lock needed;
 * the UI now draws from a snapshot (app_draw), and the lock is held per period for one render only.
 * Self-tuning: this thread publishes the geometry the PCM really runs with (au_periods_now) and counts xruns while the
 * outputs are live (au_xrun_seq); the main loop steps from the live geometry and asks for one more period
 * (au_periods_want); the PCM is reopened here — DROP, close, open, the DAC fix again as at start-up — muted, live
 * again after 0.3 s of clean output. All three words have one writer (the ARMv5 build has no atomic RMW).
 * Latency probe: the main loop stamps transport keys (ev_t_us/ev_seq, plus the poll gap before the stamping read); the
 * first period rendered after a stamp is timed to the DAC through the queue depth after its write, logged at most once a
 * second and summarised at exit. */
static int audio_periods_of(const mdj_alsa_t*al,int fallback){ return al->period?(int)(al->bufsize/al->period):fallback; }
static int16_t g_au_buf[MDJ_AUDIO_MAXP*2];                            /* the audio thread's period: static, so it never calls malloc or free — at real-time
                                                                       * priority on one core, zig's malloc lock (a spin lock) held by a lower thread would be spun
                                                                       * on until the RT throttle let that thread run (second review, finding 6) */
static void* audio_thread(void*arg){
  app_t*a=arg; g_au_self=pthread_self(); __atomic_store_n(&g_au_self_set,1,__ATOMIC_RELEASE);   /* its lines from here on go to the main loop (app_au_say) */
  thread_prio_audio(); int idle=0; int16_t*buf=g_au_buf;
  /* power-up: the DAC fix was sent before this thread started; now the settle signal (ext-mute still on), then silence,
   * then — after 0.3 s of clean output — the outputs go live. The mirror (digital out) opens after the settle so it never carries it. */
  int st=mdj_alsa_settle(mdj_alsa_write_frames,&g_alsa,audio_hp_on,a); if(st<0) app_au_say("audio: settle signal write failed at chunk %d\n",-st);
  int periods_now=audio_periods_of(&g_alsa,a->set.audio_periods); __atomic_store_n(&a->au_periods_now,periods_now,__ATOMIC_RELAXED); __atomic_store_n(&a->au_lat_frames,(uint32_t)periods_now*g_alsa.period+g_alsa.period/2,__ATOMIC_RELAXED);
  mdj_oc_reset(&a->oc,0);                                                              /* (the settle signal's frames are not in the history: nothing is claimed until they have played out) */
  if(g_pcm2[0]&&strcmp(g_pcm2,"none")){ if(mdj_mirror_open(&g_mirror,g_pcm2,44100,g_alsa.period,(unsigned)periods_now)==0) app_au_say("audio: mirror %s open\n",g_pcm2); else app_au_say("audio: no mirror (%s)\n",g_pcm2); }
  mdj_mute_t mute={0,0}; uint32_t xr=g_alsa.xruns; mdj_deck_t*last_deck=0; uint32_t last_jump=0; uint32_t seen_ev=0; uint32_t xrun_live=0; int64_t fr_ru=0;
  uint32_t lat_n=0; int64_t lat_min=0,lat_max=0,lat_sum=0,lat_log_us=0; uint32_t rewinds=0; uint32_t oc_xr=g_alsa.xruns;
  app_au_say("audio: %u x %d (%.1f ms), rewind on jumps %s, self-tuning %s\n",g_alsa.period,periods_now,1000.0*g_alsa.bufsize/g_alsa.rate,a->set.audio_rewind?"ON":"off",a->set.audio_tune?"on":"off");
  while(a->run){
    int want=__atomic_load_n(&a->au_periods_want,__ATOMIC_RELAXED);                    /* the main loop asked for another geometry */
    if(want>0&&want!=periods_now){ if(a->have_out) mdj_out_ext_mute(&a->out,1); mute.live=0; mute.good=0;
      int r=mdj_alsa_reopen(&g_alsa,g_pcm,44100,(unsigned)a->set.audio_period,(unsigned)want);
      if(r<0){ app_au_say("audio: reopen with %d x %d FAILED (%s), retrying in 1 s\n",a->set.audio_period,want,strerror(errno)); usleep(1000000); continue; }
      if(a->have_out) mdj_out_dac_fix(&a->out);                                       /* as after the open at start-up (review finding 3) */
      periods_now=audio_periods_of(&g_alsa,want); xr=g_alsa.xruns; __atomic_store_n(&a->au_periods_now,periods_now,__ATOMIC_RELAXED); __atomic_store_n(&a->au_lat_frames,(uint32_t)periods_now*g_alsa.period+g_alsa.period/2,__ATOMIC_RELAXED);
      mdj_oc_reset(&a->oc,(uint32_t)periods_now); oc_xr=g_alsa.xruns;                  /* (the queue was dropped) */
      mdj_mirror_depth(&g_mirror,(unsigned)periods_now);                              /* the mirror's level follows the main output's depth (test player 6c) */
      if(r==1) app_au_say("audio: %d periods refused by the driver, back on %u x %d\n",want,g_alsa.period,periods_now);
      else app_au_say("audio: reopened with %u x %d (%.1f ms)\n",g_alsa.period,periods_now,1000.0*g_alsa.bufsize/g_alsa.rate);
      if(periods_now!=want) __atomic_store_n(&a->au_periods_want,0,__ATOMIC_RELAXED); }                                    /* (the audio thread is the one writer of au_periods_now; a refused request is not retried every period) */
    unsigned P=g_alsa.period; if(P>MDJ_AUDIO_MAXP) P=MDJ_AUDIO_MAXP; if(P<32) P=32;
    int jumped=0; uint32_t ev; int64_t ev_t,ev_gap; int ev_key;
    uint32_t oc_h0=0,oc_ls=0,oc_le=0,oc_g; int oc_loop=0, oc_np=1; app_oc_piece_t oc_pc[2]; memset(oc_pc,0,sizeof oc_pc);   /* the period for the output clock: where the deck was, its rate and loop */
    int fr_on=__atomic_load_n(&g_fr_on,__ATOMIC_RELAXED); int64_t fr_t=fr_on?now_us():0;   /* the per-frame record (test player 6f): the render timed, the deck lock's wait with it */
    pthread_mutex_lock(&a->mx);
    { mdj_deck_t*d=a->deck; oc_g=a->oc_gen;
      if(d){ if(d!=last_deck){ last_deck=d; last_jump=d->jump_gen; }
        oc_h0=mdj_deck_heard_pos(d); oc_loop=d->loop_active&&d->loop_out!=MDJ_NOCUE; oc_ls=d->loop_in; oc_le=d->loop_out;
        uint32_t n=mdj_deck_render(d,buf,P); if(n<P) memset(buf+n*2,0,(P-n)*4); if(d->jump_gen!=last_jump){ last_jump=d->jump_gen; jumped=1; }
        oc_np=app_oc_period(d,oc_h0,P,jumped,oc_pc); }
      else { memset(buf,0,P*4); last_deck=0; oc_pc[0].n=P; }
      ev=a->ev_seq; ev_t=a->ev_t_us; ev_gap=a->ev_gap_us; ev_key=a->ev_key; }
    pthread_mutex_unlock(&a->mx);
    if(fr_on){ uint32_t fd=(uint32_t)(now_us()-fr_t); __atomic_store_n(&g_fr_au.renders,g_fr_au.renders+1,__ATOMIC_RELAXED);   /* (its one writer: words, no lock) */
      if(fd>__atomic_load_n(&g_fr_au.max_us,__ATOMIC_RELAXED)) __atomic_store_n(&g_fr_au.max_us,fd,__ATOMIC_RELAXED);
      if(fr_t-fr_ru>=1000000){ fr_ru=fr_t; app_fr_ru(g_fr_ru[1]); } }                 /* (test player 6f2: its own counts once a second, outside the lock) */
    unsigned rew=0;
    if(jumped&&a->set.audio_rewind){ unsigned margin=P+P/2; if(periods_now>3&&(unsigned)(periods_now-2)*P>margin) margin=(unsigned)(periods_now-2)*P;
      rew=mdj_alsa_rewind(&g_alsa,margin); if(rew){ rewinds++; mdj_mirror_rewind(&g_mirror,rew); mdj_oc_rewound(&a->oc,rew); } }   /* (the mirror as much, keeping
                                                                                    * its period over the main output: test player 6c) */
    int w=mdj_alsa_write(&g_alsa,buf,P); if(w<0) break;
    if(w>0) mdj_mirror_write(&g_mirror,buf,(unsigned)w);
    long q=-1;
    if(g_alsa.xruns!=oc_xr){ oc_xr=g_alsa.xruns; mdj_oc_reset(&a->oc,(uint32_t)periods_now); }   /* an xrun emptied the queue: the history no longer describes it */
    if(w>0){ app_oc_record(&a->oc,oc_pc,oc_np,(uint32_t)w,oc_loop,oc_ls,oc_le,oc_g);
      if(a->oc_on||ev!=seen_ev){ q=mdj_alsa_queued(&g_alsa); if(q>=0) mdj_oc_written(&a->oc,q,P,now_us()); } }   /* where the DAC is: DELAY after each write — while
                                                                    * the clock is read (oc_on), else only to time an event (second review, note 7) */
    if(w>0&&ev!=seen_ev){ seen_ev=ev;                                                 /* this period is the first rendered after the event */
      if(q>=0&&ev_t){ int64_t t=now_us(); long ahead=q-w; if(ahead<0) ahead=0; int64_t lat=t+(int64_t)ahead*1000000/g_alsa.rate-ev_t;
        if(!lat_n||lat<lat_min) lat_min=lat; if(!lat_n||lat>lat_max) lat_max=lat; lat_sum+=lat; lat_n++;
        if(t-lat_log_us>1000000){ lat_log_us=t; const char*kn=ev_key>=0&&ev_key<K__N?mdj_key_names[ev_key]:"?";   /* (no rewind: "queued N fr)"; it said "fr0)" before release A59) */
          if(rew) app_au_say("latency: %s -> DAC %.1f ms (+ up to %.1f ms poll gap before the read; queued %ld fr, rewound %u fr)\n",kn,lat/1000.0,ev_gap/1000.0,q,rew);
          else app_au_say("latency: %s -> DAC %.1f ms (+ up to %.1f ms poll gap before the read; queued %ld fr)\n",kn,lat/1000.0,ev_gap/1000.0,q); } } }
    int xrun=g_alsa.xruns!=xr; xr=g_alsa.xruns;
    int m=mdj_mute_step(&mute,w>0?(uint32_t)w:0,xrun);
    if(m&&a->have_out){ mdj_out_ext_mute(&a->out,m<0); if(m>0) app_au_say("audio: outputs live\n"); else app_au_say("audio: xrun -> muted, live again after %u clean frames\n",MDJ_UNMUTE_FRAMES); }
    if(m<0){ xrun_live++; __atomic_store_n(&a->au_xrun_seq,xrun_live,__ATOMIC_RELAXED); }                               /* an xrun while live: the main loop may step the buffer up */
    if(w==0){ if(++idle>=2) usleep(2000); } else idle=0; }                       /* a real-time thread must never spin: EINTR/xrun recovery paths return 0 without blocking */
  if(lat_n) app_au_say("latency: %u timed events: min %.1f ms, avg %.1f ms, max %.1f ms event -> DAC (the stamp is up to one input-poll gap late); %u rewinds; %u xruns\n",lat_n,lat_min/1000.0,(double)lat_sum/lat_n/1000.0,lat_max/1000.0,rewinds,g_alsa.xruns);
  if(a->have_out) mdj_out_ext_mute(&a->out,1);
  mdj_mirror_close(&g_mirror); return 0; }
/* the mirror's counters (test player 6c, mdj_audio.h), once a minute when they moved: its xruns, its level's corrections up and down, writes it
 * refused (the audio thread their one writer: read here as single words) */
static void app_mirror_log(app_t*a){ uint32_t v[4]={__atomic_load_n(&g_mirror.xruns,__ATOMIC_RELAXED),__atomic_load_n(&g_mirror.topped,__ATOMIC_RELAXED),
  __atomic_load_n(&g_mirror.trimmed,__ATOMIC_RELAXED),__atomic_load_n(&g_mirror.dropped,__ATOMIC_RELAXED)};
  if(g_mirror.fd<0||!memcmp(v,a->mir_logged,sizeof v)) return; memcpy(a->mir_logged,v,sizeof v);
  fprintf(stderr,"mirror: %u xruns, %u up, %u down, %u refused\n",v[0],v[1],v[2],v[3]); }

/* self-tuning (Addendum 51): an xrun while the outputs were live -> one more period than the PCM REALLY runs with (not than the settings say:
 * a stick inserted later may carry another number — review finding 1), at most once per 10 s, up to 8. The settings hold it: written ~2 s
 * later (app_settings_flush) to the stick's settings file, or --settings' — or, on a stick the player writes nothing to (MDJ_READONLY) or with
 * none, kept for this run only, which the line now says: it said "saved" on Sander's read-only stick (test player 6c; FINDINGS Addendum 80 §3).
 * The main loop's, every pass; the sim's XRUN event */
static void app_audio_step(app_t*a,int64_t t){
  uint32_t seq=__atomic_load_n(&a->au_xrun_seq,__ATOMIC_RELAXED); if(seq==a->au_xrun_seen) return;
  a->au_xrun_seen=seq; int live=__atomic_load_n(&a->au_periods_now,__ATOMIC_RELAXED);
  if(a->set.audio_tune&&live>0&&live<8&&t-a->au_step_us>10000000){ a->au_step_us=t; a->set.audio_periods=live+1; mdj_settings_touch(&a->set,t); __atomic_store_n(&a->au_periods_want,live+1,__ATOMIC_RELAXED);
    fprintf(stderr,"audio: xrun while live: stepping the buffer up to %d x %d (%.1f ms), %s\n",a->set.audio_period,live+1,1000.0*a->set.audio_period*(live+1)/44100.0,
            a->settings_from_arg||(a->stick_write&&a->stick_present)?"to be saved in the settings":"kept for this run only"); }
  else fprintf(stderr,"audio: xrun while live at %d x %d (%s)\n",a->set.audio_period,live,!a->set.audio_tune?"self-tuning off":live>=8?"at the 8-period cap: raise audio_period in the settings":"within 10 s of the last step"); }

/* ---------- UI + LEDs ---------- */
/* browser: artwork tile of the selected track, decoded when the selection changes (80x80 file, ~2 ms on the box) */
static void app_browse_art(app_t*a){
  mdj_lib_t*L=app_lib(a); const mdj_track_t*t=(a->br.mode!=1)?mdj_browse_track(&a->br,L,a->br.sel):0; uint32_t id=t?t->artwork_id:0;
  if(id==a->br_art_id) return; a->br_art_id=id; a->br_art_ok=id&&mdj_art_load(app_root(a,a->browse_remote),mdj_lib_artwork_path(L,id),0,MDJ_ART_BROWSE,MDJ_ART_BROWSE,a->br_art)==0;
  mdj_browse_art_tile=a->br_art_ok?a->br_art:0;
}
/* a screenshot as a binary PPM (the sim's SHOT, MDJ_DIAG's diag_screen.ppm): a file, never an MTD or memory device, whatever
 * --shots or the script's name says. Judged by number before the open, as --sim is (Addendum 58 review G4: `--shots /dev`
 * with `SHOT mtd0` would have written 392 KB into the boot area). */
static int app_ppm_write(const char*path,const mdj_fb_t*fb){ struct stat ps;
  if(stat(path,&ps)==0&&mdj_dev_forbidden(ps.st_mode,ps.st_rdev)){ fprintf(stderr,"%s: an MTD or memory device: refused, nothing written to it\n",path); return -1; }
  FILE*o=fopen(path,"wb"); if(!o) return -1;
  fprintf(o,"P6\n480 272\n255\n"); for(int y=0;y<272;y++) for(int x=0;x<480;x++){ uint16_t c=((const uint16_t*)(fb->mem+y*960))[x]; uint8_t rgb[3]={(uint8_t)(((c>>11)&31)<<3),(uint8_t)(((c>>5)&63)<<2),(uint8_t)((c&31)<<3)}; fwrite(rgb,1,3,o);} fclose(o); return 0; }

/* the screen's way round (mdj_fb.h): MDJ_KEYMAP.txt's ROTATE= when it names one, else the unit type's default — decided once the unit
 * type is known (logged then), and again after each keymap load (logged when it changes). Frames before it are drawn as they are */
static void app_fb_rot(app_t*a,int first){
  if(!a->fb.map||!a->fb_rot_on) return; int named=a->km.rotate>=0, r=named?a->km.rotate:mdj_fb_unit_rot(a->unit_type);
  if(r==a->fb.rot&&!first) return; mdj_fb_set_rot(&a->fb,r);
  fprintf(stderr,"fb: frames go to the panel %s (%s)%s\n",r?"turned 180 degrees":"as drawn",named?"ROTATE= in MDJ_KEYMAP.txt":"the unit type's default",
          r&&!a->fb.ram&&!a->fb.fb1&&a->fb.pages!=2?": drawn live, they cannot be turned":""); }
/* the copy to the panel (or the two-page turn): how many and what they cost, since the last line (total: this run's); one page, also
 * the share of the rows and of the 16-byte spans written (mdj_fb_copy: only what changed), and the flips that wrote nothing and those
 * that wrote the whole frame with their mean µs: the compare alone, and the panel's whole frame on top of it — what judges the copy on
 * the unit (the test player's part C) */
static void app_fb_log(app_t*a,int total){ mdj_fb_t*f=&a->fb; uint32_t n=total?f->flips:f->flips-a->fb_flips0; uint64_t s=total?f->copy_sum_us:f->copy_sum_us-a->fb_sum0;
  if(a->fb_two){ char r[40]="", m[MDJ_FB_LINE_BRIEF]; if(f->flip_fail) snprintf(r,sizeof r,"; %u flips refused",f->flip_fail);   /* the two buffers (Addendum 74): the mode, the flips, each frame's time;
                                                                                   * since test player 5 the flips a minute and the refresh measured at the start (or why not);
                                                                                   * since test player 6e where it stands: taken at the start or on retry N, not taken yet after N
                                                                                   * retries, not taken after N, none after the first 5 minutes, not measured (DECISIONS Q202, Q205) */
    int64_t t=now_us(), el=t-(total?a->fb_t0_us:a->fb_iv0_us); if(el<1) el=1; mdj_fb_refresh_text(f,m,sizeof m,1);
    if(n) fprintf(stderr,"fb: %s%u flips in %lld.%lld s, %u a minute (two buffers%s; %s), each frame drawn and flipped: mean %u us, max %u us%s\n",total?"this run: ":"",n,(long long)(el/1000000),
                  (long long)(el/100000%10),(unsigned)((uint64_t)n*60000000u/(uint64_t)el),f->rot?", drawn turned 180 degrees":"",m,(unsigned)(s/n),total?f->copy_max_us:f->iv_max_us,r);
    if(!total){ a->fb_flips0=f->flips; a->fb_sum0=f->copy_sum_us; f->iv_max_us=0; a->fb_iv0_us=t; } return; }
  uint64_t rw=total?f->rows:f->rows-a->fb_rows0, sp=total?f->spans:f->spans-a->fb_spans0, all=(uint64_t)(n?n:1)*(uint64_t)(f->h>0?f->h:1);
  uint32_t ni=total?f->idle:f->idle-a->fb_idle0, nw=total?f->whole:f->whole-a->fb_whole0; uint64_t iu=total?f->idle_us:f->idle_us-a->fb_idleus0, wu=total?f->whole_us:f->whole_us-a->fb_wholeus0;
  unsigned rpm=(unsigned)(rw*1000/all), spm=(unsigned)(sp*1000/(all*(uint64_t)(f->w>=8?f->w/8:1))); char c[192]="";
  if(f->ram) snprintf(c,sizeof c,"; rows written %u.%u%%, 16-byte spans %u.%u%%; %u wrote nothing (mean %u us), %u the whole frame (mean %u us)",rpm/10,rpm%10,spm/10,spm%10,
                      ni,(unsigned)(ni?iu/ni:0),nw,(unsigned)(nw?wu/nw:0));
  if(n) fprintf(stderr,"fb: %s%u flips, the copy to the panel%s: mean %u us, max %u us%s\n",total?"this run: ":"",n,f->rot?" (turned 180 degrees)":"",(unsigned)(s/n),total?f->copy_max_us:f->iv_max_us,c);
  if(!total){ a->fb_flips0=f->flips; a->fb_sum0=f->copy_sum_us; f->iv_max_us=0; a->fb_rows0=f->rows; a->fb_spans0=f->spans; a->fb_idle0=f->idle; a->fb_whole0=f->whole;
    a->fb_idleus0=f->idle_us; a->fb_wholeus0=f->whole_us; } }

/* the screen's two buffers (mdj_fb.h, SAFETY D8, FINDINGS Addendum 74): tried once, after the start hand-over check, and only with
 * /dev/keyb ours (the stock app holds the panel driver's node for its life). If it is refused, or anything on the way fails, the
 * copy to fb0 as before, with its one pan to page 0 (INIT-5, G1); the log says which and why */
static void app_fb_two(app_t*a){ const char*why=a->have_out?mdj_fbuf_open(&a->fb):"/dev/keyb is not this player's";
  if(!why){ char m[512]; a->fb_two=1; a->fb_t0_us=a->fb_iv0_us=now_us(); mdj_fb_refresh_text(&a->fb,m,sizeof m,0);
    fprintf(stderr,"fb: two buffers: fb0 and the panel driver's own (char 252:0), each frame drawn into the hidden one and flipped; its state normalized (one flip, 100 ms, then its one mapping, 0x3FC00 B)\n");
    fprintf(stderr,"fb: %s\n",m); return; }                                       /* the panel's refresh, measured at the start by mdj_fbuf_open (DECISIONS Q130), or why not */
  fprintf(stderr,"fb: one buffer, copied to fb0 (the fallback): the panel driver's buffer is not used: %s\n",why); mdj_fb_pan0(&a->fb); }
/* the refresh measured again (test player 6e; Sander's decisions of 2026-12-01 and 2026-12-03, DECISIONS Q202, Q205; mdj_fb.h's
 * mdj_fb_refresh_retry): once a frame, after its flip, while a retry is planned (in the first 5 minutes). Whether a track plays and the
 * transport keys pressed so far (ev_seq: a tap begun and ended between two frames, or during a pass's waits, moves it) are read under
 * the deck lock (mdj_deck_still; no deck: none plays), the pass's waits made after the lock is let go, so neither the 1 ms reader nor
 * the audio thread ever waits for them */
static void app_fb_retry(app_t*a,int64_t t){ if(!a->fb.vs_next_us) return; int still=1; uint32_t seq; char m[MDJ_FB_LINE_FULL];
  pthread_mutex_lock(&a->mx); if(a->deck) still=mdj_deck_still(a->deck); seq=a->ev_seq; pthread_mutex_unlock(&a->mx);
  if(mdj_fb_refresh_retry(&a->fb,t,still,seq,m,sizeof m)) fprintf(stderr,"fb: %s\n",m); }
/* ---------- first-boot diagnostics (mdj_diag.h, Addendum 35): MDJ_DIAG on the stick -> MDJ/diag/<n>/ ---------- */
static void diag_screen(app_t*a,const char*l1,const char*l2,const char*l3,const char*l4){
  if(!a->have_fb) return; mdj_fb_t*f=&a->fb; mdj_fb_clear(f,mdj_rgb565(0,0,0));
  mdj_fb_print(f,&MDJ_F_BIG,10,20,"DIAGNOSTICS",mdj_rgb565(255,200,60),0);
  if(l1) mdj_fb_print(f,&MDJ_F_MED,10,80,l1,mdj_rgb565(255,255,255),460); if(l2) mdj_fb_print(f,&MDJ_F_MED,10,110,l2,mdj_rgb565(255,255,255),460);
  if(l3) mdj_fb_print(f,&MDJ_F_MED,10,140,l3,mdj_rgb565(200,200,200),460); if(l4) mdj_fb_print(f,&MDJ_F_MED,10,200,l4,mdj_rgb565(120,255,140),460);
  mdj_fb_flip(f);
}
/* MDJ_DIAG is the first boot without a serial console (BRINGUP §5): a refusal the owner cannot read is a refusal with no
 * explanation at all, which is why the no-PIONEER one draws and holds (seventh review stick-4) — so do the other two
 * (Addendum 58 eighth review stick-3: they only wrote to stderr, and the flag stays, so the same boot refused again every
 * power-on with nothing on the screen). One copy of the screen and the hold; `!a->sim` keeps a sim leg's timing. */
static void diag_refused(app_t*a,const char*l1,const char*l2,const char*l3,const char*l4){
  diag_screen(a,l1,l2,l3,l4);
  for(int i=0;i<10&&!a->sim;i++){ usleep(500000); app_heartbeat(a); } }                 /* 5 s to read it */
static void app_diag(app_t*a,int kfd){
  char flag[320]; snprintf(flag,sizeof flag,"%s/MDJ_DIAG",a->stick); struct stat st; if(stat(flag,&st)!=0) return;
  if(!a->stick_present){ fprintf(stderr,"diag: MDJ_DIAG seen but the stick is not mounted?\n"); return; }
  char dir[360]; int n=0; snprintf(dir,sizeof dir,"%s/PIONEER",a->stick);
  if(stat(dir,&st)!=0||!S_ISDIR(st.st_mode)){                                         /* seventh review stick-4: each folder is made durable with a fsync of
                                                                                      * PIONEER/ for the FAT (app_fsync_chain); without one nothing is made (an
                                                                                      * empty MDJ/diag/N a boot, before), the flag stays, the screen says so */
    fprintf(stderr,"diag: no PIONEER/ on the stick: the diagnostics need a stick with a rekordbox export; nothing written, MDJ_DIAG kept\n");
    diag_refused(a,"The diagnostics need a stick with a rekordbox","export (PIONEER/): nothing written, MDJ_DIAG kept.","Starting the player...",0);
    return; }
  if(app_stick_rw(a,1)){                                                              /* a stick that cannot be made writable (write-protected: EACCES on the
                                                                                      * unit) is left read-only, as the settings' and the cues' writes leave it:
                                                                                      * nothing is tried, and no read-only remount follows, whose check would take
                                                                                      * the stick it never made writable for a FAT the kernel set read-only (the
                                                                                      * A59 check's low: stick-1's line, writes off until a re-insert) */
    fprintf(stderr,"diag: the stick cannot be made writable: nothing written, MDJ_DIAG kept\n");
    diag_refused(a,"Could not make this stick writable (write-","protected?): nothing written, MDJ_DIAG kept.","Starting the player...",0); return; }
  /* seventh review stick-1 (FINDINGS §1.5): one level at a time, each made durable (app_fsync_chain) before anything is made in it:
   * MDJ/, MDJ/diag/ (EEXIST too: the mount may be the one that made them), then MDJ/diag/N; only then the rename and the files.
   * A failure stops the diag before anything is made in that level (sixth review stick-1: S1's class). */
  for(int lv=0;lv<3;lv++){
    if(lv<2) snprintf(dir,sizeof dir,lv?"%s/MDJ/diag":"%s/MDJ",a->stick);
    else for(n=0;n<1000;n++){ snprintf(dir,sizeof dir,"%s/MDJ/diag/%d",a->stick,n); if(stat(dir,&st)!=0) break; }
    if(mkdir(dir,0755)!=0&&(lv==2||errno!=EEXIST)){ fprintf(stderr,"diag: cannot create %s: %s\n",dir,strerror(errno)); app_stick_rw(a,0);   /* the screen too, and 5 s to read it: this boot has no serial console (eighth review stick-3) */
      diag_refused(a,"Could not make the folder for the report on this","stick: use one that can be written (not NTFS,","write-protected or full). MDJ_DIAG kept.","Starting the player..."); return; }
    if(app_fsync_chain(a,dir,2-lv)!=0){ fprintf(stderr,"diag: %s could not be made durable (%s): nothing written in it\n",dir,strerror(errno)); app_stick_rw(a,0);
      diag_refused(a,"The folder for the report did not reach this","stick: use one that can be written (not NTFS,","write-protected or full). MDJ_DIAG kept.","Starting the player..."); return; } }
  fprintf(stderr,"diag: writing %s\n",dir);
  /* consume the flag FIRST (Addendum 42): renamed only at the end, a crash during the ~53 s run re-ran it on every restart */
  { char fl[400]; snprintf(fl,sizeof fl,"%s/MDJ_DIAG.done",dir); if(rename(flag,fl)!=0) fprintf(stderr,"diag: could not rename MDJ_DIAG: %s\n",strerror(errno)); else { mdj_fsync_dir_of(flag); mdj_fsync_dir_of(fl); } }
  diag_screen(a,"Collecting kernel + system information...",0,0,0);
  int found=mdj_diag_system(dir);
  char p[400]; snprintf(p,sizeof p,"%s/report.txt",dir); FILE*r=fopen(p,"w");
  if(r){ fprintf(r,"mdj_player diagnostics\n%d system files copied\nstick: %s on %s\nframebuffer: %s (%dx%d, %d bpp, stride %d, %d page(s))\ncontrol device: %s (unit type ioctl 0x%x -> %s, %d pads, jog display %s)\ninput device: %s\naudio: %s\nlibrary: %u tracks, %u playlists\nsettings: %s\n",
      found,a->stick,a->stick_dev[0]?a->stick_dev:"(directory)",a->have_fb?"open":"NOT OPEN",a->fb.w,a->fb.h,a->fb.bpp,a->fb.stride,a->fb.pages,
      a->have_out?"open":"NOT OPEN",a->unit_type,a->have_out?mdj_unit_name(a->unit_type):"-",a->npads,a->jog.kind==MDJ_JOG_HT1621?"HT1621 rings":a->jog.kind==MDJ_JOG_LEDRING?"36-LED ring":"none",
      kfd>=0?"open":"NOT OPEN",a->have_audio?"ALSA open":a->au_thread_err?"ALSA open, NO AUDIO THREAD":"NOT OPEN",a->lib.n,a->lib.npl,a->set.path); }
  /* the device only: LED walk, then 40 s of input */
  if(a->have_out&&!a->sim){
    if(r) fprintf(r,"LED walk: bit 0 .. bit 31 of the driver's LED state, one at a time, 400 ms each (film the panel; the screen names each step); the USB mux field stays MSD\n");
    for(int bit=0;bit<32;bit++){ char l[64]; snprintf(l,sizeof l,"LED WALK  bit %d",bit); mdj_out_probe_bit(&a->out,bit); diag_screen(a,"Which LED is lit? (film this)",l,0,0); usleep(400000); app_heartbeat(a); }
    mdj_out_probe_bit(&a->out,-1); }
  if(kfd>=0&&!a->sim){
    snprintf(p,sizeof p,"%s/input.txt",dir); FILE*o=fopen(p,"w"); uint8_t rec[MDJ_KEYB_REC],prev[MDJ_KEYB_REC]; memset(prev,0,sizeof prev); long nrec=0,lines=0; int64_t t0=now_us(),last_draw=0; mdj_input_t in;
    while(now_us()-t0<40*1000000LL){ int64_t t=now_us();
      int k=read(kfd,rec,MDJ_KEYB_REC);
      if(k==MDJ_KEYB_REC){ nrec++; if(memcmp(rec,prev,MDJ_KEYB_REC)||nrec==1){ memcpy(prev,rec,MDJ_KEYB_REC); mdj_input_decode(rec,&in);
          if(o){ fprintf(o,"[%ld %.3fs] keys=%08x %08x %08x pitch=%+d rot=%+d jog=%+d touch=%u shift=%u eject=%u knobs=%u,%u,%u raw=",nrec,(double)(t-t0)/1e6,in.keys[0],in.keys[1],in.keys[2],(int)in.pitch,in.rotary,in.jog,in.touch,in.shift,in.eject,in.knob[0],in.knob[1],in.knob[2]);
            for(int i=0;i<MDJ_KEYB_REC;i++) fprintf(o,"%02x",rec[i]); fputc('\n',o); lines++; } } }
      if(t-last_draw>100000){ last_draw=t; mdj_input_decode(prev,&in); char l3[96],l4[64]; snprintf(l3,sizeof l3,"keys %08x %08x %08x  pitch %+d  jog %+d",in.keys[0],in.keys[1],in.keys[2],(int)in.pitch,in.jog); snprintf(l4,sizeof l4,"%d s left   (%ld records, %ld changes)",(int)(40-(t-t0)/1000000),nrec,lines);
        diag_screen(a,"Press every button once. Jog: both ways + touch.","Pitch fader: end to end. Browse knob: turn + push.",l3,l4); }
      app_heartbeat(a); usleep(2000); }
    if(o) fclose(o); if(r) fprintf(r,"input capture: %ld records in 40 s, %ld changes written to input.txt\n",nrec,lines); }
  if(r) fclose(r);
  if(a->sim&&a->shots){                                                           /* the sim: render the capture prompt once, for the gallery */
    mdj_fb_t fb; memset(&fb,0,sizeof fb); fb.w=480; fb.h=272; fb.bpp=16; fb.stride=960; fb.pages=1; fb.len=480*272*2; fb.mem=calloc(fb.len,1); fb.fd=-1;
    mdj_fb_t keep=a->fb; int kf=a->have_fb; a->fb=fb; a->have_fb=1;
    diag_screen(a,"Press every button once. Jog: both ways + touch.","Pitch fader: end to end. Browse knob: turn + push.","keys 00000000 00000000 00000000  pitch +0  jog +0","33 s left   (3512 records, 41 changes)");
    snprintf(p,sizeof p,"%s/diag_screen.ppm",a->shots); app_ppm_write(p,&fb);
    a->fb=keep; a->have_fb=kf; free(fb.mem); }
  app_stick_rw(a,0);                                                                  /* the read-only remount syncs the stick (no sync(): R8) */
  fprintf(stderr,"diag: done (%d system files)\n",found); diag_screen(a,"Diagnostics written to MDJ/diag/ on the stick.","Starting the player...",0,0);
}

/* ---------- the per-frame record (mdj_framerec.h, test player 6f; DECISIONS Q200's first item, Q203) ---------- */
#define MDJ_FR_FLAG "/tmp/mdj_framerec"        /* `: > /tmp/mdj_framerec` starts a recording, removing it stops it (RAM on the unit) */
#define MDJ_FR_OUT "/tmp/mdj_framerec.bin"     /* written when the flag goes: tools/mdj_net.py get fetches it, tools/mdj_framerec.py reads it */
/* a frame begun (app_draw's first step, the main loop's; the sim's at its own time): its start, the decoder's urgency and the window's margins
 * then (the window's fields read as the decoder's priority reads them: hints), the rule in force, the flips and copy time so far */
static void app_fr_begin(app_t*a,const mdj_fb_t*f){ mdj_fr_rec_t*x=&a->fr_cur; memset(x,0,sizeof *x);
  a->fr_t0=now_us(); a->sim_fr_t=a->sim?a->sim_fr_t:a->fr_t0; x->kind=MDJ_FR_FRAME; x->ck[0]=x->ck[1]=MDJ_FR_NONE; g_ui_mark[0]=g_ui_mark[1]=0;
  if(mdj_decprio_high(&a->dprio)) x->flags|=MDJ_FR_URG0;
  if(a->have_track){ uint32_t b=a->win.base, l=a->win.len, w=a->win.want, top=b+l;
    x->ahead_cs=mdj_fr_cs(w>=b&&top>w?top-w:0,a->rate); x->behind_cs=mdj_fr_cs(w>b&&w<=top?w-b:0,a->rate); }
  x->rule=(uint8_t)"UABN"[a->urg_rule]; a->fr_copy0=f->copy_sum_us; a->fr_flips0=f->flips; }
/* ... drawn (app_draw's last step): the checkpoints, and the deck's state as drawn (its copy taken under the lock: no lock here) */
static void app_fr_drawn(app_t*a,const mdj_deck_t*d){ mdj_fr_rec_t*x=&a->fr_cur; if(x->kind!=MDJ_FR_FRAME) return;
  int64_t n=now_us(); x->ck[2]=mdj_fr_us(n-a->fr_t0);
  if(g_ui_mark[0]) x->ck[0]=mdj_fr_us(g_ui_mark[0]-a->fr_t0); if(g_ui_mark[1]) x->ck[1]=mdj_fr_us(g_ui_mark[1]-a->fr_t0);
  if(!d) return;
  x->flags|=MDJ_FR_DECK|(d->touched?MDJ_FR_TOUCHED:0)|(d->coast?MDJ_FR_COAST:0)|(d->master_tempo?MDJ_FR_KEYLOCK:0)|(d->clk.playing?MDJ_FR_PLAYING:0);
  x->jump=d->jump_gen; x->rate=d->clk.base_q16?(int32_t)(d->clk.rate_q32/(int64_t)d->clk.base_q16):0;
  uint32_t sn=d->clk.stops; if(a->fr_stops==0xffffffffu) a->fr_stops=sn; x->res=mdj_fr_u16(sn>=a->fr_stops?sn-a->fr_stops:sn); a->fr_stops=sn; }   /* (6f2: the silent stop's
                                                                                    * held renders since the last frame; a new deck counts from 0) */
/* the threads' own counts, once a second (the main loop's getrusage, the decoder's last, RUSAGE_THREAD: its CPU time and context switches; since
 * test player 6f2 the 1 ms reader's and the audio thread's last too, flagged when the thread runs) */
static void app_fr_second(app_t*a,int64_t t){ mdj_fr_rec_t x; memset(&x,0,sizeof x); x.kind=MDJ_FR_SECOND; volatile uint32_t m[3]={0,0,0}; app_fr_ru(m);
  x.since=m[0]; x.flip=m[1]; x.ck[0]=m[2];
  x.ck[1]=__atomic_load_n(&g_fr_dec.ru[0],__ATOMIC_RELAXED); x.ck[2]=__atomic_load_n(&g_fr_dec.ru[1],__ATOMIC_RELAXED); x.dec_us=__atomic_load_n(&g_fr_dec.ru[2],__ATOMIC_RELAXED);
  uint32_t v[6]; for(int i=0;i<6;i++) v[i]=__atomic_load_n(&g_fr_ru[i/3][i%3],__ATOMIC_RELAXED); memcpy((uint8_t*)&x+36,v,sizeof v);   /* (mdj_framerec.h: 36-59) */
  x.flags=(uint8_t)((a->rd_thread?1:0)|(a->have_audio?2:0)); mdj_fr_put(&a->fr,t,&x); }
/* ... flipped (the main loop's, after the flip; the sim's): what the decoder and the audio thread did since the last frame's flip, the
 * decoder's urgency now, the frame's time from its first store to its flip; into the ring. Once a second, the threads' counts */
static void app_fr_end(app_t*a,const mdj_fb_t*f){ mdj_fr_rec_t*x=&a->fr_cur; if(!a->fr.on||x->kind!=MDJ_FR_FRAME) return;
  int64_t ts=a->sim_fr_t;
  if(f->flips!=a->fr_flips0){ x->flags|=MDJ_FR_FLIPPED; x->flip=mdj_fr_us((int64_t)(f->copy_sum_us-a->fr_copy0)); }
  x->since=a->fr_prev_t?mdj_fr_us(ts-a->fr_prev_t):0; a->fr_prev_t=ts;
  if(mdj_decprio_high(&a->dprio)) x->flags|=MDJ_FR_URG1;
  uint32_t st=__atomic_load_n(&g_fr_dec.steps,__ATOMIC_RELAXED), du=__atomic_load_n(&g_fr_dec.dec_us,__ATOMIC_RELAXED), io=__atomic_load_n(&g_fr_dec.io_us,__ATOMIC_RELAXED);
  uint32_t rn=__atomic_load_n(&g_fr_au.renders,__ATOMIC_RELAXED), un=(uint32_t)a->win.underruns;
  x->steps=mdj_fr_u16(st-a->fr_last.steps); x->dec_us=du-a->fr_last.dec_us; x->io_us=io-a->fr_last.io_us; x->renders=mdj_fr_u16(rn-a->fr_last.renders); x->underruns=mdj_fr_u16(un-a->fr_last.under);
  a->fr_last.steps=st; a->fr_last.dec_us=du; a->fr_last.io_us=io; a->fr_last.renders=rn; a->fr_last.under=un;
  x->render_max_us=__atomic_exchange_n(&g_fr_au.max_us,0,__ATOMIC_RELAXED); x->step=(uint8_t)__atomic_load_n(&g_fr_dec.kind,__ATOMIC_RELAXED);
  x->recentres=(uint16_t)a->win.recentres; x->copies=(uint16_t)a->win.copies;
  mdj_fr_put(&a->fr,ts,x); x->kind=0xff;
  if(!a->sim&&ts-a->fr_sec_us>=1000000){ a->fr_sec_us=ts; app_fr_second(a,ts); } }
/* the main loop's look at the flag (every 100 ms on the unit; the sim's FRAMEREC event stands in for it): flag, whether it is there now. The
 * other threads count from when the ring is there until before it goes (g_fr_on); the counts taken at the start are the first frame's base */
static int app_rec_gate(app_t*a,int flag,int mine,int other,int bit,const char*who);
static void app_framerec_poll(app_t*a,int flag,const char*out){ flag=app_rec_gate(a,flag,a->fr.rec!=0,a->jrp.block!=0,2,"framerec");
  long w=0; if(!flag&&a->fr.rec) __atomic_store_n(&g_fr_on,0,__ATOMIC_RELAXED);
  int r=mdj_fr_poll(&a->fr,flag,out,MDJ_FR_CAP,(uint32_t)a->unit_type,&w);
  if(r==1){ a->fr_last.steps=g_fr_dec.steps; a->fr_last.dec_us=g_fr_dec.dec_us; a->fr_last.io_us=g_fr_dec.io_us; a->fr_last.renders=g_fr_au.renders; a->fr_last.under=(uint32_t)a->win.underruns;
    a->fr_prev_t=0; a->fr_sec_us=0; a->fr_cur.kind=0xff; a->fr_stops=0xffffffffu; __atomic_store_n(&g_fr_au.max_us,0,__ATOMIC_RELAXED); __atomic_store_n(&g_fr_on,1,__ATOMIC_RELAXED);
    fprintf(stderr,"framerec: recording each frame drawn while the flag is there (a ring of %u records: the newest kept)\n",MDJ_FR_CAP); }
  else if(r==2) fprintf(stderr,"framerec: %s: %u records (%u overwritten), %s: %ld bytes%s%s\n",a->rec_said&8?"stopped":"the flag is gone",a->fr.n,a->fr.lost,out,w,w<0?", not written: ":"",w<0?strerror(errno):"");   /* (stopped: above 44.1 kHz, Q211, Q220) */
  else if(r==3) fprintf(stderr,"framerec: no RAM for the ring: not started, tried again while the flag is there\n"); }
/* ---------- the decoder's urgency rule, switched (test player 6f; DECISIONS Q203; mdj_decprio.h) ---------- */
#define MDJ_URGENCY_FILE "/tmp/mdj_urgency"   /* "<U|A|B|N> <letter>" (RAM on the unit): Claude switches the rule over the network; the screen shows the letter only */
_Static_assert(MDJ_DEC_RULE_U==0,"the player starts under rule U, the default since test player 6f2 (DECISIONS Q217): its app_t is zeroed (calloc) and only app_urgency_poll sets a rule (test player 6f's check, low 5)");
/* the main loop's look at the file (every 100 ms on the unit; the sim's URGENCY event): a rule and letter other than those in force take effect
 * at once, the toast showing only the letter ("PRIORITY K"), so that the rules are compared blind; the file gone, the default again (rule U
 * since test player 6f2, DECISIONS Q217; no toast); anything else is ignored: not a regular file, longer than 15 bytes, or not as above. At the
 * start: rule U, no toast. Each change said in the log, with the rule */
static void app_urgency_poll(app_t*a,const char*path){ char l=0; int v=mdj_dec_rule_file(path,&l); if(!v) return;
  int r=v<0?MDJ_DEC_RULE_U:v-1; if(v<0) l=0;
  if(r==a->urg_rule&&l==a->urg_letter) return;
  a->urg_rule=r; a->urg_letter=l; __atomic_store_n(&a->dprio.rule,r,__ATOMIC_RELAXED);   /* (the decoder reads it before its next step) */
  if(l){ char m[16]; snprintf(m,sizeof m,"PRIORITY %c",l); app_toast(a,m); }
  fprintf(stderr,"urgency: %s: %s%s (DECISIONS Q203; the toast shows the letter only)\n",path,MDJ_RULE_TEXT[r],v<0?", the file gone: the default":""); }

/* Called WITHOUT the deck lock. The deck state is copied under the lock (app_deck_snap: 5.6 KB of it) and the frame is drawn from the
 * copy: a redraw takes milliseconds on the box, and the audio thread must never wait for one (Addendum 51). */
/* the UI's copy of the deck, taken under the lock: every byte but the stretcher's staging block kl_src (32 KB of the deck's 38 KB, which the
 * render fills and empties within its period; nothing drawn reads it, so the copy keeps the calloc's zeros there). The whole copy held the
 * deck lock, which the audio thread and the 1 ms reader take, for the 38 KB each frame */
static void app_deck_snap(mdj_deck_t*s,const mdj_deck_t*d){ size_t o=offsetof(mdj_deck_t,kl_src), e=o+sizeof d->kl_src;
  memcpy(s,d,o); memcpy((char*)s+e,(const char*)d+e,sizeof *d-e); }
static void app_draw(app_t*a,mdj_fb_t*f){
  if(a->fr.on) app_fr_begin(a,f);                                                /* the per-frame record (test player 6f) */
  if(a->screen==SCREEN_BROWSE&&app_have_lib(a)){ app_browse_art(a); mdj_fb_clear(f,mdj_rgb565(6,6,10)); mdj_browse_draw(f,app_lib(a),&a->br,0,0,480,272); if(a->fr.on) app_fr_drawn(a,0); return; }
  const mdj_deck_t*d=0; pthread_mutex_lock(&a->mx); if(a->deck&&a->deck_snap){ app_deck_snap(a->deck_snap,a->deck); d=a->deck_snap; }
  a->meta.sync=a->sync.sync&&!a->sync.master; a->meta.master=a->sync.master; a->meta.sync_locked=a->sync.locked; a->meta.sync_range=a->sync.out_of_range; a->meta.key_index=mdj_keyname_index(a->key_raw); a->meta.key_alnum=a->set.key_alnum;
  a->meta.peer_seen=a->peer_ip!=0; snprintf(a->meta.peer,sizeof a->meta.peer,"%s",a->peer_name); a->meta.track_remote=a->track_remote;
  a->meta.player_num=a->sync.my_num; a->meta.on_air=a->pl_onair; a->meta.players=app_pl_players(a); int hb=a->hot_bank; pthread_mutex_unlock(&a->mx);   /* (the bank: the 1 ms reader's) */
  int np=a->npads?a->npads:8;
  if(d) mdj_ui_deck_pads(f,d,&a->wave,&a->meta,MDJ_ZOOM_MS[a->zoom_i],a->elapsed,a->total,(uint32_t)((now_us()-a->t0_us)/1000),np,(np<8&&a->set.hotcue_bank)?hb:-1);
  else { mdj_fb_clear(f,mdj_rgb565(6,6,10)); mdj_fb_print(f,&MDJ_F_MED,6,6,a->have_lib?"Turn BROWSE to pick a track":a->peer_ip?"Insert a USB stick, or MENU MENU for the LINK player":"Insert a rekordbox USB stick",mdj_rgb565(200,200,220),0); }
  if(a->fr.on) app_fr_drawn(a,d);
}
/* jog center display at ~25 Hz: platter marker (1 rev = 1.8 s), cue marker, VINYL + touch icons. Since test player 6f (DECISIONS Q203, the jump
 * study's indication) the two VINYL LEDs in the jog's centre (the LED ring's units, mdj_jog.h's 0x24 and 0x25) blink, at the rate of the other
 * blinking LEDs (t: the main loop's clock, the sim's own), while a big backspin is not safe yet (mdj_pcm_backspin_ready: 12 s decoded behind,
 * the track's start or the active loop's in-point); lit as before otherwise, and off in CDJ mode as before */
static void app_jog(app_t*a,int64_t t){
  if(a->jog.kind==MDJ_JOG_NONE) return; uint32_t pos=0,cue=MDJ_JOG_NOCUE,lo=MDJ_PCM_NOPIN; int playing=0,vinyl=0,touched=0;
  pthread_mutex_lock(&a->mx); if(a->deck){ pos=mdj_deck_shown_pos(a->deck); cue=a->deck->cue; playing=a->deck->clk.playing; vinyl=a->deck->vinyl; touched=a->deck->touched;
    if(a->deck->loop_active&&a->deck->loop_out!=MDJ_NOCUE) lo=a->deck->loop_in; } pthread_mutex_unlock(&a->mx);   /* (the frame heard, as the screen: FINDINGS Addendum 77 §9) */
  int lit=vinyl; if(vinyl&&a->jog.kind==MDJ_JOG_LEDRING&&a->have_track&&!mdj_pcm_backspin_ready(&a->win,lo)) lit=(int)((t/250000)&1);
  if(a->sim&&lit!=a->vinyl_lit&&getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: vinyl lights %s at %lld ms\n",lit?"on":"off",(long long)(t/1000));
  a->vinyl_lit=lit;
  mdj_jog_update(&a->jog,pos,a->rate?a->rate:44100,cue,playing,lit,touched);
}
/* the LEDs the player's state asks for (mdj_output.h's map: each only where the unit type has that LED). The source of the library the
 * browser shows, a track loaded or not: USB its own stick's, LINK the other player's. The deck's: PLAY, CUE, the loop, SLIP, KEYLOCK
 * (LED_MT, the master tempo), SYNC, MASTER, the hot cue buttons; VINYL (the jog mode), REV, and the AUTO LOOP button whose loop runs, as
 * long as that button again would exit it (the loop it set, its in-point where it put it: act_key), with SHIFT's 1/8-1 beat on the
 * same four buttons. No deck: the source alone (the first record clears the rest: mdj_out_flush). The sim (its LEDS event) blinks
 * nothing: blinking LEDs read lit or dark by the state */
static void app_led_state(app_t*a){
  mdj_out_t*o=&a->out; mdj_deck_t*d=a->deck; int blink=a->sim?0:(now_us()/250000)&1;
  mdj_led(o,LED_USB,app_have_lib(a)&&!a->browse_remote); mdj_led(o,LED_LINK,a->browse_remote);
  if(!d) return;
  mdj_led(o,LED_PLAY,d->clk.playing?1:blink); mdj_led(o,LED_CUE,d->clk.playing?blink:1);
  mdj_led(o,LED_LOOP_IN,d->loop_in!=MDJ_NOCUE); mdj_led(o,LED_LOOP_OUT,d->loop_out!=MDJ_NOCUE); mdj_led(o,LED_RELOOP,d->loop_active);
  mdj_led(o,LED_SLIP,d->slip?(d->slipping?blink:1):0); mdj_led(o,LED_MT,d->master_tempo);   /* SLIP lit; blinking while the audible clock is away from the shadow (slip scratch/loop/reverse/pause), as the stock driver's slip blink does */
  mdj_led(o,LED_SYNC,a->sync.sync&&!a->sync.master?((a->sync.locked&&!a->sync.out_of_range)?1:blink):0); mdj_led(o,LED_MASTER,a->sync.master);   /* SYNC blinks while catching or out of range (Addendum 53) */
  for(int i=0;i<8;i++){ int n=app_pad_logical(a,i); mdj_led(o,LED_HOT1+i,n>=0&&d->hot[n]!=MDJ_NOCUE); }   /* a button's LED shows the cue it drives in the current bank */
  mdj_led(o,LED_VINYL,d->vinyl); mdj_led(o,LED_REV,d->reverse);
  int al=d->loop_active&&a->al_key>=K_AUTO_LOOP_2&&a->al_key<=K_AUTO_LOOP_1&&d->loop_in==a->al_in?(a->al_key-K_AUTO_LOOP_2)&3:-1;   /* (K_AUTO_LOOP_1_8 .. _1 on the buttons of 2 .. 16) */
  for(int i=0;i<4;i++) mdj_led(o,LED_AUTO_LOOP_2+i,al==i);
}
/* the LEDs the state asks for, computed under the deck lock (the 1 ms reader changes the deck at any time), and posted: the reader writes
 * the record (it is the one thread that reads and writes /dev/keyb, FINDINGS Addendum 78 §1); without it the main loop writes it here */
static void app_leds(app_t*a){ if(!a->have_out) return; uint32_t want=0; int w=0;
  pthread_mutex_lock(&a->mx); app_led_state(a); a->rd.led_live=1; if(!a->rd_thread&&a->out.dirty){ a->out.dirty=0; want=a->out.want; w=1; } pthread_mutex_unlock(&a->mx);
  if(w&&mdj_rd_led_flush(&a->out,want,0)<0){ pthread_mutex_lock(&a->mx); a->out.dirty=1; pthread_mutex_unlock(&a->mx); } }   /* (a refused record: tried again with the next state) */

/* ---------- LINK: the other player's stick (Addendum 53) ---------- */
/* (under the deck lock: the playlist's index, MDJ_BROWSE_MAX entries, is kept for the next playlist, not freed: player-1, app_unload;
 * app_browse_open allocates it, with the lock let go) */
static void app_browse_reset(app_t*a,int remote){ uint32_t*keep=a->br.idx; memset(&a->br,0,sizeof a->br); a->br.idx=keep; a->br.rows=18; a->br.sort=a->set.browse_sort&3; a->br.remote=remote; if(remote) snprintf(a->br.remote_name,sizeof a->br.remote_name,"%s",a->peer_name[0]?a->peer_name:"player"); a->br_art_id=0; a->br_art_ok=0; }
/* BROWSE on a row of the playlist list (the drain's and the sim's OPEN, the deck lock held): the playlist's index is allocated the
 * first time, with the lock let go as the drain lets it go for a load (the 1 ms reader acts on no key meanwhile: mdj_rd_may_act), and
 * then kept (app_browse_reset), so mdj_browse_open_selected's own calloc is never reached under the lock (player-1). 1 = opened */
static int app_browse_open(app_t*a){
  if(!a->br.idx){ pthread_mutex_unlock(&a->mx); uint32_t*x=calloc(MDJ_BROWSE_MAX,sizeof *x);
    if(!x) fprintf(stderr,"browse: no memory for a playlist's list\n");               /* said with the lock let go too: stdio's has no priority inheritance */
    pthread_mutex_lock(&a->mx); if(!x) return 0; a->br.idx=x; }
  return mdj_browse_open_selected(&a->br,app_lib(a)); }
/* the LINK library job: STAT the peer's export.pdb; unchanged since our copy -> LJ_SAME; else fetch it to RAM and parse it into
 * lj.lib. Touches only a->lj (and reads lj_cancel); its last act is lj_state. The old copy stays in a->rlib until the main thread
 * swaps (it may be on screen meanwhile): at most one library (~2.5 MB at the 4096-track cap) more for the swap, plus the RAM copy of
 * the pdb, at most MDJ_LINK_PDB_MAX (second review, C: the copy sits in /tmp, which is RAM on the box). */
enum { LJ_IDLE=0, LJ_BUSY, LJ_OK, LJ_FAIL, LJ_SAME };
#define MDJ_LINK_PDB "PIONEER/rekordbox/export.pdb"
#define MDJ_LINK_PDB_MAX (8L<<20)   /* ~1.5 KB a track on a big export: past the parser's 4096-track cap with room to spare */
static void* app_link_job(void*arg){
  app_t*a=arg; int st=LJ_FAIL; int64_t t0=now_us(); a->lj.msg="LINK: NO LIBRARY ON THE OTHER PLAYER";
  if(mdj_link_stat(a->lj.ip,mdj_link_client_port,MDJ_LINK_PDB,&a->lj.size,&a->lj.mt)==0){
    if(a->lj.size>MDJ_LINK_PDB_MAX) a->lj.msg="LINK: LIBRARY TOO BIG";
    else if(a->lj.have_prev&&a->lj.prev_ip==a->lj.ip&&a->lj.prev_mt==a->lj.mt&&a->lj.prev_size==a->lj.size) st=LJ_SAME;
    else { a->lj.bytes=mdj_link_fetch(a->lj.ip,mdj_link_client_port,MDJ_LINK_PDB,a->lj.path,MDJ_LINK_PDB_MAX,&a->lj_cancel);
      if(a->lj.bytes<=0) a->lj.msg="LINK: LIBRARY FETCH FAILED";
      else { int k=mdj_lib_load(&a->lj.lib,a->lj.path); unlink(a->lj.path); if(k>0) st=LJ_OK; else { mdj_lib_free(&a->lj.lib); a->lj.msg="LINK: BAD LIBRARY"; } } } }   /* (a library with no tracks is freed too: it held its tables) */
  a->lj.us=now_us()-t0; MDJ_LINK_SET(a->lj_state,st); return 0;
}
/* main loop / sim, WITHOUT the deck lock: the finished job's result (1 browsing the peer, -1 failed, 0 nothing finished yet) */
static int app_link_poll(app_t*a){
  if(!a->lj_running) return 0; int st=MDJ_LINK_GET(a->lj_state);
  if(st==LJ_BUSY){ if((uint32_t)((now_us()-a->t0_us)/1000)+300>a->toast_until_ms) app_toast(a,"LINK: LOADING LIBRARY..."); return 0; }   /* the toast stays up while it loads */
  if(a->lj_thread){ pthread_join(a->lj_th,0); a->lj_thread=0; } a->lj_running=0; MDJ_LINK_SET(a->lj_state,LJ_IDLE);   /* (after the join, the job's fields are ours) */
  if(st==LJ_FAIL){ app_toast(a,a->lj.msg); fprintf(stderr,"link: %s's library: %s\n",a->lj.name,a->lj.msg); return -1; }
  if(!app_ip_alive(a,a->lj.ip)){ if(st==LJ_OK) mdj_lib_free(&a->lj.lib); app_toast(a,"LINK LOST"); fprintf(stderr,"link: %s went away while its library loaded\n",a->lj.name); return -1; }   /* its owner, not whoever we would browse next (third review) */
  mdj_lib_t old=a->rlib; int had=st==LJ_OK&&a->have_rlib;                          /* the copy it replaces: freed after the lock (player-1, app_unload) */
  pthread_mutex_lock(&a->mx);
  if(st==LJ_OK){ a->rlib=a->lj.lib; memset(&a->lj.lib,0,sizeof a->lj.lib); a->have_rlib=1; a->rlib_ip=a->lj.ip; a->rlib_mtime=a->lj.mt; a->rlib_size=a->lj.size; }
  a->browse_remote=1; app_browse_reset(a,1); snprintf(a->br.remote_name,sizeof a->br.remote_name,"%s",a->lj.name); mdj_lib_sort(&a->rlib,a->br.sort); if(a->screen==a->lj.screen) a->screen=SCREEN_BROWSE; pthread_mutex_unlock(&a->mx);   /* the browser shows it — unless the DJ went to another screen meanwhile */
  if(st==LJ_OK) fprintf(stderr,"link: library of %s: %ld bytes in %.2f s, %u tracks, %u playlists%s\n",a->lj.name,a->lj.bytes,a->lj.us/1e6,a->rlib.n,a->rlib.npl,mem_str());   /* (after the lock: mem_str
                                                                                    * opens /proc/self/status, and stdio's FILE is the allocator's) */
  else fprintf(stderr,"link: library of %s unchanged since our copy (%u tracks): not fetched again\n",a->lj.name,a->rlib.n);   /* LJ_SAME */
  if(had) mdj_lib_free(&old);
  app_toast(a,"LINK: THE OTHER PLAYER'S STICK"); return 1;
}
/* MENU -> LINK, WITHOUT the deck lock: starts the job. The sim waits for it right here — the same thread code as on the box (TSan sees
 * the hand-over), and a deterministic session. 0 started/browsing, -1 not possible */
static int app_link_browse(app_t*a){
  if(a->lj_running){ app_toast(a,"LINK: LOADING LIBRARY..."); return 0; }
  if(!a->peer_ip){ app_toast(a,"NO PLAYER ON THE LINK PORT"); return -1; }
  memset(&a->lj,0,sizeof a->lj); a->lj.ip=a->peer_ip; snprintf(a->lj.name,sizeof a->lj.name,"%s",a->peer_name[0]?a->peer_name:"the other player");
  a->lj.have_prev=a->have_rlib; a->lj.prev_ip=a->rlib_ip; a->lj.prev_mt=a->rlib_mtime; a->lj.prev_size=a->rlib_size; a->lj.screen=a->screen;
  int pl=snprintf(a->lj.path,sizeof a->lj.path,"%s/mdj_link_export.pdb",a->sim&&a->shots?a->shots:"/tmp");     /* RAM on the box (/tmp); unlinked right after the parse */
  if(pl<0||pl>=(int)sizeof a->lj.path){ app_toast(a,"LINK: CANNOT START"); return -1; }                            /* (only a sim --shots path that long) */
  MDJ_LINK_SET(a->lj_cancel,0); MDJ_LINK_SET(a->lj_state,LJ_BUSY); a->lj_running=1;
  a->lj_thread=mdj_thread_start(&a->lj_th,app_link_job,a)==0;
  if(!a->lj_thread){ if(!a->sim){ a->lj_running=0; MDJ_LINK_SET(a->lj_state,LJ_IDLE); app_toast(a,"LINK: CANNOT START"); return -1; } app_link_job(a); }
  if(a->sim){ while(MDJ_LINK_GET(a->lj_state)==LJ_BUSY) usleep(1000); return app_link_poll(a)>0?0:-1; }
  app_toast(a,"LINK: LOADING LIBRARY..."); return 0;
}
static void app_link_leave(app_t*a){ if(!a->browse_remote) return; a->browse_remote=0; app_browse_reset(a,0); if(a->have_lib) mdj_lib_sort(&a->lib,a->br.sort); }   /* (under the lock) back to the stick's library */

/* ---------- input handling: the 1 ms reader and the main loop (FINDINGS Addendum 78 §1; mdj_reader.h) ---------- */
/* the keys whose action touches nothing but the deck — and the reader's own state: the AUTO LOOP button and LOOP ROLL's, the hot cue
 * bank, the latency stamp, the sync's "tell the peers now" — so the 1 ms reader acts on them at once, under the deck lock, when no key
 * waits in the mailbox (mdj_rd_open). A cue point set or deleted registers its pre-roll through the main loop (app_cues_changed). Not
 * PLAY with BEAT SYNC on and not master: its start in phase (app_sync_align) reads the output clock and the settings and logs, so the
 * main loop starts it. Every other key — the settings (QUANTIZE, VINYL, MASTER TEMPO, TIME, RANGE, ZOOM, WAVE, AUTO CUE, LOOP SIZE and
 * SHIFT's KEY SHIFT on it), the screen and the browser (BROWSE, BACK, MENU, SORT), TRACK SEARCH's loads, SYNC, MASTER, KEY SYNC, KEY -/+
 * — goes to the main loop through the mailbox, as does any key while one waits there */
static int app_key_deck_only(const app_t*a,int k){
  if(k>=K_AUTO_LOOP_2&&k<=K_LOOP_ROLL) return 1;                                   /* AUTO LOOP 2-16 and SHIFT's 1/8-1, LOOP ROLL */
  switch(k){
    case K_PLAY: return !(a->sync.sync&&!a->sync.master);
    case K_CUE: case K_HOT1: case K_HOT2: case K_HOT3: case K_HOT4: case K_HOT5: case K_HOT6: case K_HOT7: case K_HOT8:
    case K_LOOP_IN: case K_LOOP_OUT: case K_RELOOP: case K_LOOP_HALF: case K_LOOP_DOUBLE: case K_AUTOLOOP: case K_BEAT_LOOP:
    case K_CALL_PREV: case K_CALL_NEXT: case K_SLIP: case K_DIR_REVERSE: case K_SEARCH_BACK: case K_SEARCH_FWD:
    case K_PITCH_BEND_DOWN: case K_PITCH_BEND_UP: case K_BEAT_JUMP_BACK: case K_BEAT_JUMP_FWD: case K_MEMORY: case K_DELETE: return 1;
    default: return 0; } }
/* a transport key going down: the latency probe's stamp (Addendum 51: the read's time, and the time since the read before, which the
 * press happened somewhere in) and the peers told at once. Under the lock */
static void app_key_stamp(app_t*a,int k,int64_t t_us,int64_t dt_us){ a->ev_t_us=t_us; a->ev_gap_us=dt_us; a->ev_seq++; a->ev_key=k; mdj_sync_touch(&a->sync); }
/* the reader's copy of the settings its actions read (the main loop's, under the lock: at each pass over the mailbox and after each key) */
static void app_rd_settings(app_t*a){ a->rd.hotcue_bank=a->set.hotcue_bank; a->rd.beatjump=a->set.beatjump; }
/* ONE read of /dev/keyb, the deck lock held: the 1 ms reader's (app_reader), the sim's raw records, or the main loop's own when the
 * reader could not start. It allocates nothing, prints nothing (but the sim's trace) and waits for nothing: the hatch; the SHIFT tap;
 * the keys' edges as the input handler judged them before (Addenda 42, 51, 58), each deck-only key acted on at once when nothing waits
 * in the mailbox, every other one posted, in order, with the physical button and the time of this read; the BROWSE knob through its
 * filter on this read's own time (mdj_rotary.h: "moves with the reads"), its counts posted; the fader's level kept for the main loop;
 * the jog and the touch line fed to the deck every MDJ_RD_FEED_US and at once on a change of the touch line (mdj_rd_jog), while nothing
 * of the keys waits; and, while the jog recorder runs, this read and the deck's state (mdj_jogrec.h) */
static void app_rd_step(app_t*a,const mdj_input_t*in,int64_t t_us,int64_t dt_us){
  mdj_rd_t*r=&a->rd; const mdj_input_t*pv=&r->prev; int shift=in->shift_down;   /* SHIFT is active-low (mdj_input.h, Addendum 42) */
  mdj_rd_gap(r,t_us);
  /* SHIFT+EJECT held 3 s, then let go -> the stock app and its updater (mdj_hatch.h): the driver's own GPIO fields, so it works on the
   * first boot whatever the (placeholder) button map, screen or audio do. What it asks of the main loop waits in sticky flags (never in
   * the mailbox: a full one cannot lose it) */
  switch(mdj_hatch_buttons(&a->hatch,in->shift_down,in->eject_down,t_us)){
    case MDJ_HATCH_TOAST: r->hatch_toast=1; break;
    case MDJ_HATCH_READY: r->hatch_ready=1; break;                                         /* the hand-over waits for the release (B2) */
    case MDJ_HATCH_GO: r->hatch_go=1; break; }
  /* SHIFT on its own (Addendum 51): pressed and released within 600 ms with nothing else touched meanwhile flips the hot cue
   * bank. Anything used while it is down (a ladder button, mapped or not, the browse encoder, EJECT for the hatch) makes it an
   * ordinary SHIFT. The bank is the reader's (the HOT buttons go through it at once); its toast and log line the main loop's */
  if(!shift) a->shift_seen_up=1;                                                    /* like the hatch: armed only once SHIFT has been seen released (a zero-filled or stuck record never flips) */
  if(shift&&!pv->shift_down){ a->shift_t_us=t_us; a->shift_used=!a->shift_seen_up; }
  if(shift&&(in->eject_down||in->rotary||(in->keys[0]&in->keys[1]&in->keys[2])!=MDJ_LADDER_NONE)) a->shift_used=1;   /* (a button the map leaves without a function too) */
  if(!shift&&pv->shift_down&&!a->shift_used&&t_us-a->shift_t_us>=30000&&t_us-a->shift_t_us<600000&&r->hotcue_bank&&(a->npads?a->npads:8)<8){   /* 30-600 ms: a one-record glitch on the SHIFT line is not a tap */
    a->hot_bank^=1; r->bank_flips++; r->bank_now=(int8_t)a->hot_bank; }
  /* a key goes down when its button does, the SHIFT layer as SHIFT is then (mdj_key_down), and stays down while the button is held,
   * whatever SHIFT does meanwhile; a key the SHIFT layer gave acts unshifted (SHIFT+SEARCH back is SYNC, not SHIFT+SYNC's MASTER) */
  for(int k=0;k<K__N;k++){ int pn=mdj_key_pos(&a->km,in,k), od=(int)(a->kd>>k&1), nd=od?pn:pn&&!mdj_key_pos(&a->km,pv,k)&&mdj_key_down(&a->km,in,k); if(nd!=od){
    a->kd^=(uint64_t)1<<k; int ks=a->km.layer[k]?0:shift, key=k;
    if(a->sim&&getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: key %s %s\n",mdj_key_names[k],nd?"down":"up");
    if(k>=K_HOT1&&k<=K_HOT8){ int n=app_pad_logical_b(a,k-K_HOT1,r->hotcue_bank); if(n<0) continue; key=K_HOT1+n; }   /* physical button -> cue through the bank, as it is at this read */
    if(mdj_rd_may_act(r)&&app_key_deck_only(a,key)){                              /* at once */
      if(nd&&app_key_is_transport(k)) app_key_stamp(a,k,t_us,dt_us);
      a->rd_ctx=1; act_key(a,key,nd,ks); a->rd_ctx=0; r->fast++;
      if(a->sim&&getenv("MDJ_SIM_RDTRACE")) fprintf(stderr,"sim: reader: %s %s at once\n",mdj_key_names[key],nd?"down":"up"); }
    else { mdj_rd_push_key(r,key,k,nd,ks,t_us,dt_us); r->slow++;                   /* to the main loop, in order */
      if(a->sim&&getenv("MDJ_SIM_RDTRACE")) fprintf(stderr,"sim: reader: %s %s to the main loop\n",mdj_key_names[key],nd?"down":"up"); } } }
  int rot=mdj_rot_filter(&a->rot,a->km.browse_dir<0?-in->rotary:in->rotary,t_us,dt_us);   /* BROWSE_DIR= (MDJ_KEYMAP.txt); the knob's false counts against the turn dropped (mdj_rotary.h) */
  if(rot) mdj_rd_push_rot(r,rot,shift,t_us,dt_us);
  r->pitch=in->pitch; r->have_pitch=1;
  mdj_rd_count(r,t_us,in->jog); mdj_rd_touch(r,in->touched);                      /* when the jog's counts arrive; the touch line's shape */
  { int jog=a->km.jog_dir<0?-in->jog:in->jog; int16_t fd; uint32_t fdt; int ft;   /* JOG_DIR= (MDJ_KEYMAP.txt) */
    if(mdj_rd_jog(r,jog,dt_us,in->touched,a->deck?a->deck->touched:in->touched,mdj_rd_may_act(r),&fd,&fdt,&ft)&&a->deck){ mdj_jog(a->deck,fd,fdt,ft);
      if(a->sim&&getenv("MDJ_SIM_RDTRACE")) fprintf(stderr,"sim: reader: jog fed %d in %u us, touched %d, VINYL %d\n",fd,fdt,ft,a->deck->vinyl); }
    int32_t nc; int64_t ndt; int nk=mdj_rd_nudge(r,jog,dt_us,mdj_rd_may_act(r),&nc,&ndt);   /* the nudge: every read (test player 6b, mdj_nudge.h), after
                                                                                    * the touch line's change reached the model; and since test player 6g what waited, read by
                                                                                    * read (mdj_rd_nudge_next) */
    if(nk==1&&a->deck) mdj_deck_nudge_read(a->deck,nc,ndt); else if(nk==2) while(mdj_rd_nudge_next(r,&nc,&ndt)) if(a->deck) mdj_deck_nudge_read(a->deck,nc,ndt); }
  if(a->jr.on){ mdj_deck_t*d=a->deck; mdj_jr_read(&a->jr,t_us,in->jog,in->touched,dt_us);   /* the jog recorder: this read, then the deck's state after it */
    mdj_jr_state(&a->jr,t_us,d!=0,d&&d->clk.playing,d&&d->vinyl,d&&d->master_tempo,d&&d->reverse,d?d->clk.pitch_q16:0,1); }   /* (the level: A, the only one since
                                                                                    * DECISIONS Q174) */
  r->prev=*in;
}
/* the jog the reads hold since the last feed, fed now (the sim at the end of an input event, its records coming singly; the main
 * loop after a pass over the mailbox reopened it), the lock held */
static void app_rd_jog_take(app_t*a){ int16_t fd; uint32_t fdt; int ft; mdj_rd_t*r=&a->rd;
  if(mdj_rd_jog_take(r,r->prev.touched,a->deck?a->deck->touched:r->prev.touched,mdj_rd_may_act(r),&fd,&fdt,&ft)&&a->deck){ mdj_jog(a->deck,fd,fdt,ft);
    if(a->sim&&getenv("MDJ_SIM_RDTRACE")) fprintf(stderr,"sim: reader: jog fed %d in %u us, touched %d, VINYL %d\n",fd,fdt,ft,a->deck->vinyl); }
  int32_t nc; int64_t ndt; while(mdj_rd_nudge_take(r,mdj_rd_may_act(r),&nc,&ndt)) if(a->deck) mdj_deck_nudge_read(a->deck,nc,ndt); }   /* (the nudge's too, read by read) */
/* the START and STOP TIME knobs (test player 6c, mdj_knob.h; two since its follow-up), the main loop's, the lock held: from the last record read,
 * each calibration's byte on the CDJ's scale and its time T(v); when one changes on a unit with the knobs, the deck's brake and start
 * (app_ramp_frames). And the raw bytes, for the session's calibration: 1 when they changed since they were last logged and that was a second
 * ago or more (the line after the lock: app_input_drain) */
static void app_knob_time(app_t*a){ mdj_rd_t*r=&a->rd; if(!r->reads) return; int ch=!a->knob_have;
  for(int k=0;k<2;k++){ uint32_t t=mdj_knob_t_us(mdj_knob_v(&a->kcal[k],r->prev.knob[a->kcal[k].byte])); if(t!=a->knob_us[k]){ a->knob_us[k]=t; ch=1; } }
  if(ch){ a->knob_have=1; if(a->deck&&mdj_knob_unit(a->unit_type)) app_ramp_frames(a,a->deck); } }
static int app_knob(app_t*a){ mdj_rd_t*r=&a->rd; if(!r->reads) return 0;
  app_knob_time(a);
  int64_t now=a->sim?a->sim_now_us:now_us();
  if((a->knob_said&&!memcmp(a->knob_logged,r->prev.knob,3))||(a->knob_said&&now-a->knob_log_us<1000000)) return 0;
  memcpy(a->knob_logged,r->prev.knob,3); a->knob_said=1; a->knob_log_us=now; return 1; }
/* the knobs' calibration file (the main loop's, about every 100 ms on the unit; the sim's KNOBCAL): valid content takes effect, the file gone puts
 * the defaults back (START knob[0], STOP knob[1], 0-254 since test player 6d: mdj_knob.h), anything else is ignored; a change said in the log */
static void app_knob_poll(app_t*a,const char*path){ mdj_knob_cal_t c[2]={a->kcal[0],a->kcal[1]}; int v=mdj_knob_file(path,c); if(v<0) mdj_knob_cal_default(c); else if(!v) return;
  if(!memcmp(c,a->kcal,sizeof c)) return;
  pthread_mutex_lock(&a->mx); memcpy(a->kcal,c,sizeof c); a->knob_have=0; app_knob_time(a); pthread_mutex_unlock(&a->mx);   /* (the times worked out again at once) */
  fprintf(stderr,"knob: start byte %d, %d-%d; stop byte %d, %d-%d%s\n",c[0].byte,c[0].kmin,c[0].kmax,c[1].byte,c[1].kmin,c[1].kmax,v<0?" (default)":""); }
#define MDJ_KNOBCAL_FILE "/tmp/mdj_knobcal"   /* "start <byte 0-2> <kmin> <kmax>", "stop ..." (RAM on the unit): the session's calibration without a rebuild */
/* the main loop's pass over what the reader posted (the device's every pass; the sim's after each record, or once a block with
 * MDJ_SIM_DRAIN=block), WITHOUT the deck lock held: the hatch's prompts and its hand-over, the hot cue bank's toast, then each event in
 * the order it was read — a key as the input handler acted on it before (the browser, the loads, the settings, SYNC; act_key for the
 * rest), a turn of the BROWSE knob — each key counted done after its action; the fader's latest level; the pre-rolls when a cue point
 * changed (registered outside the lock) */
static void app_input_drain(app_t*a){
  mdj_rd_t*r=&a->rd; mdj_rd_ev_t e; uint32_t cf[MDJ_PCM_NCUE]; int nc=-1, nb=0;
  pthread_mutex_lock(&a->mx);
  app_rd_settings(a);
  if(r->have_pitch) a->in.pitch=r->pitch;                                          /* (TEMPO RANGE below and the settings' push act on the fader as it stands) */
  if(r->hatch_toast){ r->hatch_toast=0; app_toast(a,"KEEP HOLDING: STOCK FIRMWARE"); }
  if(r->hatch_ready){ r->hatch_ready=0; app_toast(a,"RELEASE: STOCK FIRMWARE"); }   /* the hand-over waits for the release (B2) */
  if(r->hatch_go){ r->hatch_go=0; app_request_handover(a,"SHIFT+EJECT held 3 s"); }
  while(a->rd_bank_said!=r->bank_flips){ a->rd_bank_said++; int b=r->bank_now^(int)((r->bank_flips-a->rd_bank_said)&1);   /* each flip in turn */
    app_toast(a,b?"HOT CUES E-H":"HOT CUES A-D"); fprintf(stderr,"hot cue bank: the buttons now drive %s\n",b?"E-H":"A-D"); }
  while(mdj_rd_pop(r,&e)){
    if(e.kind==MDJ_RD_EV_ROT){ int rot=e.val, shift=e.shift;
      if(rot&&app_have_lib(a)){ if(a->screen!=SCREEN_BROWSE) a->screen=SCREEN_BROWSE; if(shift) mdj_browse_jump_letter(&a->br,app_lib(a),rot>0?1:-1); else mdj_browse_move(&a->br,app_lib(a),rot); }
      continue; }
    int k=e.key, nd=e.down, ks=e.shift;
    if(nd&&app_key_is_transport(e.val)) app_key_stamp(a,e.val,e.t,e.dt);            /* (the physical button, as before: the probe times the press from its read) */
    if(k==K_BROWSE_PUSH){ if(nd){ mdj_lib_t*L=app_lib(a); if(a->screen==SCREEN_BROWSE&&app_have_lib(a)){ if(a->br.mode==1){ app_browse_open(a); } else { const mdj_track_t*t=mdj_browse_track(&a->br,L,a->br.sel); if(t){ int rem=a->browse_remote; pthread_mutex_unlock(&a->mx); app_load_track(a,t,rem); pthread_mutex_lock(&a->mx); a->screen=SCREEN_DECK; } } } else a->screen=SCREEN_BROWSE; } }
    else if(k==K_BACK){ if(nd){ if(a->screen==SCREEN_BROWSE){ if(a->br.mode==2) mdj_browse_open_playlists(&a->br); else if(a->br.mode==1){ a->br.mode=0; a->br.sel=0; a->br.top=0; } else if(a->browse_remote) app_link_leave(a); else a->screen=SCREEN_DECK; } else a->screen=SCREEN_BROWSE; } }
    else if(k==K_TRACK_SEARCH_BACK||k==K_TRACK_SEARCH_FWD){ if(nd) app_track_search(a,k==K_TRACK_SEARCH_FWD?1:-1); }
    else if(k==K_MENU&&ks){ if(nd){ pthread_mutex_unlock(&a->mx); app_rb_settings(a,1); pthread_mutex_lock(&a->mx); } }
    else if(k==K_MENU){ if(nd&&a->screen==SCREEN_BROWSE){ if(a->browse_remote&&a->br.mode!=0){ a->br.mode=0; a->br.sel=0; a->br.top=0; } else if(a->browse_remote) app_link_leave(a);
        else if(a->br.mode==0&&app_have_lib(a)) mdj_browse_open_playlists(&a->br); else if(a->br.mode==1&&a->peer_ip){ pthread_mutex_unlock(&a->mx); app_link_browse(a); pthread_mutex_lock(&a->mx); } else { a->br.mode=0; a->br.sel=0; a->br.top=0; } }   /* tracks -> playlists -> LINK (when a player is heard) -> tracks */
      else if(nd&&a->screen!=SCREEN_BROWSE&&!a->have_lib&&a->peer_ip){ pthread_mutex_unlock(&a->mx); app_link_browse(a); pthread_mutex_lock(&a->mx); } }   /* no stick of our own: MENU goes straight to the LINK player */
    else if(k==K_SORT){ if(nd&&app_have_lib(a)&&a->br.mode!=1){ a->br.sort=(a->br.sort+1)%MDJ_SORT_N; if(a->br.mode==0){ mdj_lib_sort(app_lib(a),a->br.sort); a->br.sel=0; a->br.top=0; } app_setting_changed(a); } }
    else act_key(a,k,nd,ks);
    app_rd_settings(a); mdj_rd_key_done(r); }                                      /* (a settings load the key made reaches the reader's copy first) */
  if(r->have_pitch&&(r->pitch!=a->pitch_applied||!a->have_pitch)){ a->have_pitch=1; a->pitch_applied=r->pitch; act_pitch(a,r->pitch); }
  int ksay=app_knob(a);                                                             /* the START/STOP TIME knob (test player 6c) */
  if(r->cues_dirty){ r->cues_dirty=0; nc=app_cue_frames(a,cf,&nb); }
  if(!a->rd_thread) app_rd_jog_take(a);                                             /* the main loop's own read (the sim's records, or the device's with the reader off:
                                                                                    * DECISIONS Q147) fed once, at its pass, as test player 5.1 fed every read; the reader's
                                                                                    * next read feeds what it holds */
  __atomic_store_n(&a->dprio.back,a->deck&&mdj_deck_back(a->deck),__ATOMIC_RELAXED);   /* the deck's transport playing backwards, for the decoder's rule U
                                                                                    * (test player 6f2's check, M1; DECISIONS Q221): once a pass, under the lock */
  pthread_mutex_unlock(&a->mx);
  if(ksay) fprintf(stderr,"knob: %u %u %u: start %u ms, stop %u ms\n",a->knob_logged[0],a->knob_logged[1],a->knob_logged[2],(a->knob_us[0]+500)/1000,(a->knob_us[1]+500)/1000);   /* (the raw bytes and the
                                                                                    * time on the CDJ's scale: outside the lock) */
  if(nc>=0) mdj_pcm_set_cues(&a->win,cf,nc,nb);                                     /* the pre-rolls of the cue points set or deleted (outside the lock: it allocates) */
}
/* the main loop's input, once a pass: with the 1 ms reader off (DECISIONS Q147's switch, or a thread that could not start) its own read of
 * /dev/keyb through the reader's step, as test player 5.1 read it once a pass (each read's jog fed at its pass: app_input_drain); then
 * the pass over what was read (app_input_drain). tests/rdmain_test.c runs it on a stand-in device */
static void app_input_pass(app_t*a,int kfd,int64_t t,int64_t*last){ uint8_t rec[MDJ_KEYB_REC];
  if(!a->rd_thread&&kfd>=0){ int r=read(kfd,rec,MDJ_KEYB_REC); pthread_mutex_lock(&a->mx); if(r==MDJ_KEYB_REC){ mdj_input_t in; mdj_input_decode(rec,&in); app_rd_step(a,&in,t,t-*last); *last=t; } else a->rd.read_errs++; pthread_mutex_unlock(&a->mx); }   /* (no reader thread) */
  app_input_drain(a); }
/* the sim's raw records (BUTTONS, LADDER, DELTAS): each a read of the 1 ms reader at its time, then the main loop's pass over the mailbox
 * (with MDJ_SIM_DRAIN=block, once a render block instead: the order through a slow main loop); at the event's end what the reads hold of
 * the jog fed (its records come singly: on the unit the reads go on) */
static void app_sim_read(app_t*a,const uint8_t*rec,int64_t t,int64_t dt){ mdj_input_t in; uint8_t r2[MDJ_KEYB_REC]; memcpy(r2,rec,sizeof r2); memcpy(r2+37,a->sim_knob,3); mdj_input_decode(r2,&in);   /* (the knob's
                                                                                    * bytes as the sim's KNOB set them: in every record, as on the unit) */
  pthread_mutex_lock(&a->mx); app_rd_step(a,&in,t,dt); pthread_mutex_unlock(&a->mx); if(!a->sim_drain_block) app_input_drain(a); }
static void app_sim_read_end(app_t*a){ pthread_mutex_lock(&a->mx); app_rd_jog_take(a); pthread_mutex_unlock(&a->mx); }
/* the sim's PUSH (test player 6b): its reads up to `upto` (us of the sim's time: the render's), each a raw record a millisecond through the real
 * decode and the reader's step, the jog's count the driver's sample every 6 ms (wheel_getacc_scratch) of a platter at dps degrees a second, the
 * counts a turn the unit's (JOG=); after the push's end and its 150 ms of reads, what the track moved against the deck's tempo, from the frame
 * heard (the nudge's shift), and the nudge's clock at its start (where its 60 ms blocks fall: tests/nudge_check.py) */
static void app_sim_push(app_t*a,int64_t upto,uint32_t rendered){
  while(a->sim_push.on&&a->sim_push.next<=upto){ int64_t t=a->sim_push.next, k=(t-a->sim_push.t0)/6000*6000, m=(int64_t)a->sim_push.ms*1000; if(k>m) k=m;
    int64_t v=a->sim_push.dps<0?-(int64_t)a->sim_push.dps:a->sim_push.dps, c=v*(a->km.jog_ticks>0?a->km.jog_ticks:2048)*k/360000000; if(a->sim_push.dps<0) c=-c;
    int32_t dl=(int32_t)(c-a->sim_push.done); a->sim_push.done=c;
    uint8_t r[MDJ_KEYB_REC]; memset(r,0,sizeof r); memset(r,0xff,12); r[30]=1; r[32]=1; r[34]=(uint8_t)(a->sim_push.touched!=0); r[41]=(uint8_t)(dl&0xff); r[42]=(uint8_t)((dl>>8)&0xff);
    app_sim_read(a,r,t,1000); a->sim_push.next+=1000;
    if(a->sim_push.next>a->sim_push.end){ a->sim_push.on=0; app_sim_read_end(a);
      pthread_mutex_lock(&a->mx); mdj_deck_t*d=a->deck; int64_t mv=d?(int64_t)mdj_deck_heard_pos(d)-a->sim_push.h0:0, fr=(int64_t)rendered-a->sim_push.r0,
        nom=d?((fr*d->clk.pitch_q16>>16)*d->clk.base_q16>>16):0, sh=mv-nom; uint32_t rt=a->rate?a->rate:44100; pthread_mutex_unlock(&a->mx);
      fprintf(stderr,"sim: push %+d deg/s for %d ms (%lld counts%s, nudge clock %lld us): the track moved %+lld frames against the tempo's (%+lld tenths of a ms)\n",
              (int)a->sim_push.dps,a->sim_push.ms,(long long)c,d&&d->master_tempo?", KEYLOCK":"",(long long)a->sim_push.n0,(long long)sh,(long long)(sh*10000/(int64_t)rt)); } } }
/* the sim's JOGFILE (test player 6c): its reads up to `upto` (us of the sim's time), each a raw record through the real decode and the reader's step,
 * the jog's count the trace's change since its read before, the touch line its level; a change of its PLAY state a press of PLAY at that read */
static void app_sim_jogfile(app_t*a,int64_t upto){ struct mdj_jf_rd*q=a->sim_jf.r;
  while(a->sim_jf.i<a->sim_jf.n&&a->sim_jf.t0+q[a->sim_jf.i].t<=upto){ int i=a->sim_jf.i++, j=i?i-1:0;
    if(q[i].pl!=q[j].pl){ pthread_mutex_lock(&a->mx); if(a->deck) mdj_play_pause(a->deck); pthread_mutex_unlock(&a->mx); }
    int32_t dl=q[i].c-q[j].c; if(dl>32767) dl=32767; if(dl<-32768) dl=-32768;
    uint8_t r[MDJ_KEYB_REC]; memset(r,0,sizeof r); memset(r,0xff,12); r[30]=1; r[32]=1; r[34]=q[i].tl; r[41]=(uint8_t)(dl&0xff); r[42]=(uint8_t)((dl>>8)&0xff);
    app_sim_read(a,r,a->sim_jf.t0+q[i].t,i?q[i].t-q[j].t:1000); }
  if(a->sim_jf.n&&a->sim_jf.i>=a->sim_jf.n){ app_sim_read_end(a); free(q); a->sim_jf.r=0; a->sim_jf.n=a->sim_jf.i=0; } }
/* the 1 ms reader's thread (mdj_reader.h's loop): SCHED_FIFO MDJ_RD_PRIO, below the audio thread; the one thread that reads /dev/keyb and
 * writes its LED records from the start of the main loop on */
static void app_rd_dev_step(void*ctx,const mdj_input_t*in,int64_t t,int64_t dt){ app_rd_step((app_t*)ctx,in,t,dt); }
static int app_rd_dev_led(void*ctx,uint32_t*want){ app_t*a=ctx; if(!a->rd.led_live||!a->out.dirty) return 0; a->out.dirty=0; *want=a->out.want; return 1; }
static int app_rd_dev_stop(void*ctx){ return ((app_t*)ctx)->rd.stop; }
static void app_rd_dev_failed(void*ctx){ ((app_t*)ctx)->rd.read_errs++; }
#define MDJ_NOREADER_FLAG "/tmp/mdj_noreader"   /* DECISIONS Q147: there as the player starts, the 1 ms reader stays off (RAM on the unit) */
/* 1 when FLAG is there (the reader not to start), said in the log; else 0 */
static int app_noreader(const char*flag){ if(access(flag,F_OK)!=0) return 0;
  fprintf(stderr,"input: %s is there: the 1 ms reader is not started (DECISIONS Q147); the main loop reads /dev/keyb once a pass, as test player 5.1 did\n",flag); return 1; }
static void app_rd_dev_busy(void*ctx,uint32_t skipped,uint32_t kept){ app_t*a=ctx; a->rd.skips+=skipped; a->rd.kept+=kept; }
static void app_rd_dev_pace(void*ctx,uint32_t f,uint32_t sl){ app_t*a=ctx; a->rd.pace_fast+=f; a->rd.pace_slow+=sl; }   /* (DECISIONS Q160: the minute's line) */
static void app_rd_dev_tick(void*ctx,int64_t t){ app_t*a=ctx; if(__atomic_load_n(&g_fr_on,__ATOMIC_RELAXED)&&t-a->fr_rd_ru_us>=1000000){ a->fr_rd_ru_us=t; app_fr_ru(g_fr_ru[0]); } }   /* (test player 6f2:
                                                                                    * the reader's own counts for the per-frame record, once a second, the lock let go) */
static void* app_reader(void*arg){
  app_t*a=arg; g_rdt=pthread_self(); __atomic_store_n(&g_rdt_set,1,__ATOMIC_RELEASE);   /* (test player 6g's fix round) named: a line said on this thread is not printed, only counted */
  struct sched_param sp={.sched_priority=MDJ_RD_PRIO}; int e=pthread_setschedparam(pthread_self(),SCHED_FIFO,&sp);
  while(pthread_mutex_trylock(&a->mx)) usleep(1000);                               /* (never waits in the deck lock, as its loop: DECISIONS Q157) */
  a->rd.fifo_err=e; pthread_mutex_unlock(&a->mx);
  mdj_rd_dev_t d; memset(&d,0,sizeof d); d.fd=a->out.keyb_fd; d.mx=&a->mx; d.ctx=a; d.out=&a->out;
  d.step=app_rd_dev_step; d.led=app_rd_dev_led; d.stop=app_rd_dev_stop; d.failed=app_rd_dev_failed; d.busy=app_rd_dev_busy; d.pace=app_rd_dev_pace; d.tick=app_rd_dev_tick;
  mdj_rd_loop(&d); __atomic_store_n(&g_rdt_set,0,__ATOMIC_RELEASE); return 0; }
/* the main loop, once a pass: how many lines said on the reader's thread were not printed (none expected: SAFETY D5; rdmain_test [7]) */
static void app_rd_say(void){ static uint32_t said; uint32_t n=__atomic_load_n(&g_rdt_unsaid,__ATOMIC_RELAXED); if(n==said) return;
  fprintf(stderr,"reader: %u line(s) said on the 1 ms reader's thread, not printed (it never prints: SAFETY D5)\n",n-said); said=n; }

/* ---------- the jog recorder (mdj_jogrec.h, FINDINGS Addendum 78 §2; DECISIONS Q145) ---------- */
#define MDJ_JR_FLAG "/tmp/mdj_jogrec"          /* `: > /tmp/mdj_jogrec` starts a recording, removing it stops it (RAM on the unit) */
#define MDJ_JR_OUT "/tmp/mdj_jogrec.bin"       /* written when the flag goes: tools/mdj_net.py get fetches it, tools/mdj_jogrec.py reads it */
/* the main loop's look at the flag (every 100 ms on the unit; the sim's JOGREC event stands in for it): flag, whether it is there now */
/* the two recorders never record at once (test player 6f's check, its low 4; SAFETY D4: the box's worst case leaves little room): a flag that
 * appears while the other recorder records waits, said once, and its recording starts at the first look after the other has stopped. Neither
 * records while the track loaded is above 44.1 kHz (DECISIONS Q211: above 48 kHz; since Q220, 2026-12-05, 48 kHz too; SAFETY D4: a recorder
 * put the worst case over the budget there): a recording under way stops at the first look with such a track loaded, as when its flag goes
 * (its file written whole, its memory given back), and a flag waits, each said once; the recording starts at the first look with the track
 * at 44.1 kHz or below, or none loaded */
static int app_rec_gate(app_t*a,int flag,int mine,int other,int bit,const char*who){
  if(flag&&a->have_track&&a->rate>44100){ if(!(a->rec_said&bit<<2)){ a->rec_said|=bit<<2; fprintf(stderr,"%s: paused: a %u Hz track, no recording above 44.1 kHz (DECISIONS Q211, Q220)\n",who,a->rate); } return 0; }
  a->rec_said&=~(bit<<2);
  if(flag&&!mine&&other){ if(!(a->rec_said&bit)){ a->rec_said|=bit; fprintf(stderr,"%s: waits: the other recorder runs (one at a time, SAFETY D4)\n",who); } return 0; }
  a->rec_said&=~bit; return flag; }
static void app_jogrec_poll(app_t*a,int flag,const char*out){ flag=app_rec_gate(a,flag,a->jrp.block!=0,a->fr.rec!=0,1,"jogrec");
  long w=0; int r=mdj_jr_poll(&a->jr,&a->jrp,&a->mx,flag,out,MDJ_JR_CAP,(uint32_t)a->unit_type,(uint32_t)a->km.jog_ticks,a->km.jog_dir<0?-1:1,3333,&w);   /* (3333: the deck's
                                                                                    * platter, 1.8 s a turn: mdj_deck_init's, which nothing changes) */
  if(r==1) fprintf(stderr,"jogrec: recording every read of /dev/keyb and the deck's state while the flag is there (at most %u records, %u s at 1 kHz)\n",MDJ_JR_CAP,MDJ_JR_CAP/1000);
  else if(r==2){ uint32_t n=a->jr.n, nr=a->jr.n_read; const char*why=a->rec_said&4?"stopped":"the flag is gone";   /* (the block is unmapped by now: its counts only;
                                                                                    * stopped: above 44.1 kHz, Q211, Q220) */
    if(w>=0) fprintf(stderr,"jogrec: %s: %u records (%u reads, %u of the deck's state)%s written to %s, %ld bytes\n",why,n,nr,n-nr,a->jr.full?", the block full: the recording stopped there,":"",out,w);
    else fprintf(stderr,"jogrec: %s: %u records, but %s could not be written (%s)\n",why,n,out,strerror(errno)); }
  else if(r==3&&!a->jrp.said_full){ a->jrp.said_full=1; fprintf(stderr,"jogrec: no RAM for the recording (%u KiB): not started, tried again while the flag is there\n",(unsigned)(MDJ_JR_CAP*sizeof(mdj_jr_rec_t)/1024)); }
  else if(r==4) fprintf(stderr,"jogrec: the block is full (%u records): the recording stopped there; remove the flag to write it\n",MDJ_JR_CAP);
}
/* --audio PERIOD:PERIODS[:REWIND] wins over whatever a stick's settings file says, every time one is loaded (Addendum 51 review) */
static void app_audio_cli(app_t*a){ if(!a->audio_cli) return; a->set.audio_period=mdj_settings_clamp_period(a->cli_period); a->set.audio_periods=mdj_settings_clamp_periods(a->cli_periods); if(a->cli_rewind>=0) a->set.audio_rewind=!!a->cli_rewind; a->set.audio_tune=0; }

/* ---------- stick + library (hot-plug: Addendum 35) ---------- */
/* where the stick's block devices are listed, and where nodes udev has not made go (the checker uses the same directory);
 * MDJ_SYSBLOCK / MDJ_NODEDIR are for host tests, which must never see — let alone mount — the PC's own disks */
static const char*sysblock(void){ const char*e=getenv("MDJ_SYSBLOCK"); return e&&*e?e:"/sys/block"; }
static const char*nodedir(void){ const char*e=getenv("MDJ_NODEDIR"); return e&&*e?e:"/tmp/mdj_dev"; }
/* FAT first, the stock app's own options; NTFS read-only like the stock app (Addendum 42) */
static int stick_try_mount(const char*node,const char*dir){   /* 1 vfat, 2 ntfs, 0 neither (a->stick_fs: app_stick_kro) */
  return mount(node,dir,"vfat",MS_RDONLY|MS_NOATIME,"utf8")==0?1:mount(node,dir,"ntfs",MS_RDONLY,"nls=utf8")==0?2:0; }
/* is the block device behind the mount still there? sysfs (/sys/block/sda/sda1) answers without touching the device;
 * without sysfs the node itself (udev removes it). The sim has no device: its USB events drive the state instead. */
static int app_stick_probe(app_t*a){
  if(a->sim) return !a->sim_usb_absent;
  if(!a->stick_dev[0]) return 1;
  const char*base=strrchr(a->stick_dev,'/'); base=base?base+1:a->stick_dev; char disk[96]; snprintf(disk,sizeof disk,"%s",base);
  size_t l=strlen(disk); while(l>1&&disk[l-1]>='0'&&disk[l-1]<='9') disk[--l]=0;      /* sda1 -> sda */
  char p[224]; struct stat st;
  const char*sb=sysblock();
  if(stat(sb,&st)==0){ if(strcmp(disk,base)) snprintf(p,sizeof p,"%s/%s/%s",sb,disk,base); else snprintf(p,sizeof p,"%s/%s",sb,disk); return stat(p,&st)==0; }
  return stat(a->stick_dev,&st)==0;
}
/* the stick is gone: stop touching it, drop the library, detach the mount; the deck keeps playing what the window holds
 * (up to 40 s), and is paused when that runs out (main loop). Nothing is written anywhere until it is back. */
static void app_stick_gone(app_t*a){
  if(!a->stick_present) return;
  a->stick_present=0; a->stick_write=0; a->cue_write=0; a->under_at_gone=a->win.underruns; a->hatch_checked=0;   /* re-inserted: look for MDJ_STOCK again */
  a->bad_pdb_size=a->bad_pdb_mtime=a->bad_pdb_ino=0;                                /* and try its library again */
  if(a->have_track&&!a->track_remote) mdj_src_offline(&a->mp3,1);
  if(a->link_serving) mdj_link_serve_on(&a->link,0);
  mdj_lib_t old=a->lib; int had=a->have_lib;                                       /* freed after the lock (player-1, app_unload) */
  pthread_mutex_lock(&a->mx);
  if(had){ memset(&a->lib,0,sizeof a->lib); a->have_lib=0; if(!a->browse_remote){ uint32_t*keep=a->br.idx; memset(&a->br,0,sizeof a->br); a->br.idx=keep; a->br_art_ok=0; a->br_art_id=0; } }   /* (the
                                                                                    * playlist's index kept: app_browse_reset) */
  if(a->screen==SCREEN_BROWSE&&!a->browse_remote) a->screen=SCREEN_DECK;
  pthread_mutex_unlock(&a->mx);
  if(had) mdj_lib_free(&old);
  if(!a->sim){ umount2(a->stick,MNT_DETACH); }
  a->meta.no_usb=1;
  fprintf(stderr,"usb: %s removed (track %s)\n",a->stick_dev[0]?a->stick_dev:"stick",a->have_track?"keeps playing from the window":"none loaded");
  app_toast(a,"USB REMOVED");
}
/* the device is still there but our mount of it is gone: cdmp_supervisor's long-EJECT action is `umount -l /tmp/0`
 * (Addendum 42), and anything else on the box could do the same. The loaded track keeps reading through the detached
 * mount; mount the device again and carry on (the library in memory names the same paths). */
static void app_stick_remount(app_t*a){
  int fs=a->sim?!a->sim_usb_absent:stick_try_mount(a->stick_dev,a->stick);
  if(fs){ if(!a->sim) a->stick_fs=fs;          /* (a sim has no device: its own USB state answers the mount, exactly as
                                                                                  * app_stick_probe's sim branch does, so a leg can drive both arms — the
                                                                                  * `a->sim||` this replaces left the one below reachable in no sim at all,
                                                                                  * and the sim differed from the device where nothing said so
                                                                                  * (tests/stickwrite_test.c; this review's fix-up round)) */
    app_settings_rearm(a);                                                       /* the settings back-off counts per mount, and this is one (the eighth review's stick-1) */
    fprintf(stderr,"usb: the mount of %s on %s had vanished (long-EJECT umount?): mounted again\n",a->stick_dev,a->stick); return; }
  fprintf(stderr,"usb: the mount of %s on %s vanished and the device will not mount again: treated as removed\n",a->stick_dev,a->stick);
  app_stick_gone(a);
}
/* the keymap, PITCH=, JOG=, ROTATE=, the directions and the LED map built afresh at each mount (app_mount_stick): the defaults, this stick's MDJ_KEYMAP.txt,
 * then (once the unit type is known: a->km_unit, every mount after the first) the unit type's own — on the MDJ-900 the first unit's
 * measured maps (HARDWARE-ABI, 2026-11-16) — so what one stick's file set no longer stays in force on the next (the eighth review's
 * critic-2; a deleted line took a restart). Not its suggested reset's flaw: PLAY and CUE, which the defaults leave without a button on
 * every unit type but the MDJ-900's, keep the button they had when the defaults and this stick's file leave them unmapped (an explicit
 * PLAY=- in the file still unmaps it). The overrides applied are returned, *kold the old NAME=word:bit lines */
static int app_km_build(app_t*a,int*kold){
  char p[300]; snprintf(p,sizeof p,"%s/MDJ_KEYMAP.txt",a->stick); mdj_keymap_t km; mdj_keymap_default(&km); mdj_led_reset(); int ov=mdj_keymap_load(&km,p,kold,mdj_led_map_line);
  if(a->km_unit){ mdj_keymap_unit(&km,a->unit_type); mdj_led_unit(a->unit_type); }
  for(int i=0;i<2;i++){ int k=i?K_CUE:K_PLAY; if(km.bank[k]<0&&!km.named[k]&&a->km.bank[k]>=0){ km.bank[k]=a->km.bank[k]; km.centre[k]=a->km.centre[k]; km.win[k]=a->km.win[k]; km.layer[k]=a->km.layer[k]; } }
  pthread_mutex_lock(&a->mx); a->km=km; pthread_mutex_unlock(&a->mx);          /* read into a copy, the map taken under the lock: the 1 ms reader decodes the keys
                                                                                    * with it (FINDINGS Addendum 78 §1); a track playing keeps the JOG= it was loaded with,
                                                                                    * the next load takes this one. Its LED_NAME=bit lines too (mdj_output.h): one reader
                                                                                    * and one log, the BOM, line ends, overlong lines, line numbers and the log's cap
                                                                                    * alike (Addendum 58 review F22) */
  return ov; }
static int app_mount_stick(app_t*a){
  if(a->sim&&a->sim_usb_absent) return -1;
  char p[300]; snprintf(p,sizeof p,"%s/PIONEER/rekordbox/export.pdb",a->stick); struct stat st;
  if(stat(p,&st)!=0&&!a->stick_present&&!a->sim){ mkdir(a->stick,0755);
    /* every partition of every stick, as the boot-time look does (mdj_stick.h): the first that holds a library is used,
     * else the first that mounts; MDJ_STOCK on ANY of them hands the unit over (reviewer finding B5) */
    mdj_stick_cand_t c[MDJ_STICK_MAXCAND]; int n=mdj_stick_candidates(sysblock(),"/dev",nodedir(),c,MDJ_STICK_MAXCAND);
    if(n<0){ static const char*fb[]={"/dev/sda1","/dev/sda","/dev/sdb1","/dev/sdb","/dev/sdc1","/dev/sdc","/dev/sdd1","/dev/sdd"}; n=0;   /* no sysfs */
      for(int i=0;i<(int)(sizeof fb/sizeof*fb);i++){ memset(&c[n],0,sizeof c[n]); snprintf(c[n].node,sizeof c[n].node,"%s",fb[i]); snprintf(c[n].name,sizeof c[n].name,"%s",fb[i]+5); n++; } }
    int first=-1, use=-1;
    for(int i=0;i<n&&use<0;i++){
      int fs=stick_try_mount(c[i].node,a->stick); if(!fs) continue; a->stick_fs=fs;
      if(mdj_hatch_dir(a->stick)){ snprintf(a->stick_dev,sizeof a->stick_dev,"%s",c[i].node); a->stick_present=1; a->hatch_checked=1;
        fprintf(stderr,"usb: MDJ_STOCK on %s: handing the unit to the stock app\n",c[i].node); app_request_handover(a,"MDJ_STOCK on the stick"); return -1; }
      if(stat(p,&st)==0) use=i;
      else { if(first<0) first=i; umount2(a->stick,MNT_DETACH); } }
    int fs=use<0&&first>=0?stick_try_mount(c[first].node,a->stick):0; if(fs){ use=first; a->stick_fs=fs; }
    if(use>=0){ snprintf(a->stick_dev,sizeof a->stick_dev,"%s",c[use].node); a->stick_present=1; a->hatch_checked=1; } }
  /* MDJ_STOCK on the stick: hand the unit to the stock app, once per insertion, library or not (a stick with just that
   * file and the stock .gci must work) — the boot-time check in mdj_checker.sh misses a stick inserted after power-on */
  if((a->stick_present||a->sim)&&!a->hatch_checked){ a->hatch_checked=1;
    if(mdj_hatch_dir(a->stick)){ fprintf(stderr,"usb: MDJ_STOCK on the stick: handing the unit to the stock app\n"); app_request_handover(a,"MDJ_STOCK on the stick"); return -1; } }
  if(stat(p,&st)!=0) return -1;
  if((int64_t)st.st_size==a->bad_pdb_size&&(int64_t)st.st_mtime==a->bad_pdb_mtime&&(int64_t)st.st_ino==a->bad_pdb_ino) return -1;   /* the same unreadable export as a second ago */
  int n=mdj_lib_load(&a->lib,p); if(n<=0){ a->bad_pdb_size=st.st_size; a->bad_pdb_mtime=st.st_mtime; a->bad_pdb_ino=st.st_ino; fprintf(stderr,"library: %s has no track this player can read: browsing stays off until it changes\n",p); return -1; }   /* (mdj_lib_load freed what it allocated: the second review's leak) */ a->have_lib=1; if(!a->browse_remote){ a->br.sort=a->set.browse_sort&3; a->br.rows=18; a->br.mode=0; } mdj_lib_sort(&a->lib,a->set.browse_sort&3);
  int back=!a->stick_present||a->mp3.offline; a->stick_present=1; a->meta.no_usb=0; if(a->link_serving) mdj_link_serve_on(&a->link,1);
  if(a->have_track&&a->mp3.offline){ a->mp3_reopen=1; }                                  /* the decoder thread swaps the stream and carries on */
  if(back&&a->have_track){ app_toast(a,"USB READY"); fprintf(stderr,"usb: stick back (%s), library reloaded\n",a->stick_dev[0]?a->stick_dev:a->stick); }
  int kold=0, ov=app_km_build(a,&kold);
  if(kold) fprintf(stderr,"keymap: %d line(s) of MDJ_KEYMAP.txt in the old NAME=word:bit form ignored: the buttons are ladder values, NAME=Bbank:centre (mdj_input_test shows them)\n",kold);
  app_fb_rot(a,0);                                                                   /* a ROTATE= line on a stick inserted later */
  a->stick_write=!mdj_dir_readonly(a->stick); a->cue_fail=0;       /* MDJ_READONLY* in the stick root, any case or extension, as MDJ_STOCK*
                                                                                    * (Notepad's "MDJ_READONLY.txt" left write-back on: review finding F13) */
  if(!a->settings_from_arg){ snprintf(a->set.path,sizeof a->set.path,"%s/MDJ/mdj_settings.txt",a->stick); int ns=mdj_settings_load(&a->set,NULL); app_audio_cli(a); a->set.dirty=0; app_settings_rearm(a); if(ns>0) app_apply_settings(a); fprintf(stderr,"settings: %s (%d keys)\n",a->set.path,ns>0?ns:0); }   /* this stick's own settings win over a change still pending from the stick before (dirty=0), and the back-off counts its three tries for this mount (the eighth review's stick-1) */
  a->cue_write=a->set.cue_write&&a->stick_write&&(!a->sim||a->sim_save_cues);   /* after this stick's own settings: their cue_write=0 holds from power-on (it was read after the flag was set: Addendum 58) */
  app_rb_settings(a,0);
  fprintf(stderr,"library: %d tracks, %u playlists; keymap overrides: %d; cue write-back %s\n",n,a->lib.npl,ov,a->cue_write?"on":"off"); return n;
}

/* ---------- simulation ---------- */
static const int16_t*g_dbg_ref; static uint32_t g_dbg_refn; static int g_dbg_bad;
static void dbg_hook(uint32_t frame,const int16_t*pcm,uint32_t n,const char*where){ if(!g_dbg_ref) return; for(uint32_t i=0;i<n&&frame+i<g_dbg_refn;i++) if(pcm[i*2]!=g_dbg_ref[(frame+i)*2]||pcm[i*2+1]!=g_dbg_ref[(frame+i)*2+1]){ if(g_dbg_bad++<3) fprintf(stderr,"decoder hook: %s chunk at frame %u wrong from +%u (got %d,%d ref %d,%d)\n",where,frame,i,pcm[i*2],pcm[i*2+1],g_dbg_ref[(frame+i)*2],g_dbg_ref[(frame+i)*2+1]); return; } }
/* the sim's frames (MDJ_SIM_FPS): the model of fb0 holds the frame drawn (480x272, stride 960), turned when rot is 180 (its pixels in
 * reverse order); and the flips since o, as the FRAMES event and the end of the session log them (the test player's part C) */
static int app_fb_shows(const mdj_fb_t*f){ const uint16_t*d=(const uint16_t*)f->map,*s=(const uint16_t*)f->ram; size_t n=(size_t)f->w*(size_t)f->h;
  for(size_t i=0;i<n;i++) if(d[i]!=s[f->rot?n-1-i:i]) return 0; return 1; }
static void app_frames_log(const mdj_fb_t*f,const mdj_fb_t*o,uint32_t bad){ uint32_t n=f->flips-o->flips; char b[48]="every flip"; if(bad) snprintf(b,sizeof b,"%u of them NOT",bad);
  fprintf(stderr,"sim: frames: %u flips (%s), %u wrote nothing, %u the whole frame; rows written %llu of %llu, 16-byte spans %llu of %llu; the model of fb0 held the frame after %s\n",n,f->rot?"turned 180 degrees":"as drawn",
          f->idle-o->idle,f->whole-o->whole,(unsigned long long)(f->rows-o->rows),(unsigned long long)n*(unsigned)f->h,(unsigned long long)(f->spans-o->spans),(unsigned long long)n*(unsigned)f->h*(unsigned)(f->w/8),b); }
static int run_sim(app_t*a,const char*out,const char*script){
  FILE*sc=fopen(script,"r"); if(!sc){ perror(script); return 1; } a->sim_out=fopen(out,"wb"); if(!a->sim_out){ perror(out); return 1; }
  mdj_fb_t fb; memset(&fb,0,sizeof fb); fb.w=480; fb.h=272; fb.bpp=16; fb.stride=960; fb.pages=1; fb.len=480*272*2; fb.mem=calloc(fb.len,1); fb.fd=-1; a->sim_fb=fb.mem?&fb:0;
  /* MDJ_SIM_FPS=n (1-50): a frame every 1000/n ms of the sim's time, drawn and presented through mdj_fb_flip to a model of fb0 (RAM, one
   * page as on the unit), the way round the device would (the unit type's, ROTATE= over it); after every flip the model must hold the
   * frame. FRAMES logs the flips since the last FRAMES (app_frames_log); the end of the session too */
  mdj_fb_t pf=fb, pf0; pf.mem=0; int pfps=0; int64_t pnext=0; uint32_t pbad=0;
  { const char*e=getenv("MDJ_SIM_FPS"); int v=e?atoi(e):0; if(v>=1&&v<=50&&(pf.map=calloc(pf.len,1))){ mdj_fb_offscreen(&pf); if(pf.ram){ pfps=v; mdj_fb_set_rot(&pf,a->km.rotate>=0?a->km.rotate:mdj_fb_unit_rot(a->unit_type)); } } }
  pf0=pf;
  char line[256]; int64_t t_ms=0; int16_t buf[PERIOD*2]; uint32_t rendered=0; int shots=0; int last_under=0; char last_ev[64]="(none)"; uint32_t sim_copies=0;
  uint32_t st_seen=0, st_gen=0;                                                               /* the silent stop's held renders (test player 6f2): the deck's count, its generation */
  uint32_t sp=PERIOD; { const char*e=getenv("MDJ_SIM_PERIOD"); int v=e?atoi(e):0; if(v>=32&&v<=PERIOD) sp=(uint32_t)v; }
  { const char*e=getenv("MDJ_SIM_DRAIN"); a->sim_drain_block=e&&!strcmp(e,"block"); }   /* (FINDINGS Addendum 78 §1) */   /* MDJ_SIM_PERIOD: the render block, the main loop
                                                                                              * passing after each (96 frames: the device's 2 ms; review F17) */
  uint32_t stall_to=0; int64_t jitter_fr=0;                                                  /* STALL: the frames the catch-up ends at; JITTER: the next publication's offset (Addendum 58) */
  int64_t rt0=now_us();                                                                       /* --net: the wall clock at rendered time 0 */
  if(!a->sim_net){ a->pln.fd[0]=a->pln.fd[1]=a->pln.fd[2]=-1; a->pln.wake[0]=a->pln.wake[1]=-1; }   /* no network: the beat mailbox alone (app_sim_beat_take) */
  int64_t oc_q=(int64_t)a->set.audio_periods*a->set.audio_period; a->au_lat_frames=(uint32_t)oc_q;   /* the output clock: each block heard behind a full buffer of the device's geometry (mdj_outclock.h) */
  int blk_tr=getenv("MDJ_SIM_BLOCKS")!=0; if(blk_tr) fprintf(stderr,"sim: blocks: heard %lld frames after they are written, sync_trim_us %d\n",(long long)oc_q,a->set.sync_trim_us);   /* MDJ_SIM_BLOCKS:
                                                                                              * what the output clock records, the truth the beat checks hold the beats to (review F35) */
  /* self-check: MDJ_SIM_REF=<sequential decode .raw> compares every block rendered at rate 1.0 outside loops */
  int16_t*ref=0; long refn=0; { const char*rp=getenv("MDJ_SIM_REF"); if(rp){ ref=(int16_t*)slurp(rp,&refn); refn/=4; } } int ref_bad=0;
  g_dbg_ref=ref; g_dbg_refn=(uint32_t)refn; mdj_pcm_debug_hook=dbg_hook;
  while(!a->handover&&fgets(line,sizeof line,sc)){ long when; char ev[32]; int arg1=0,arg2=0; char sarg[128]=""; if(line[0]=='#'||sscanf(line,"%ld %31s",&when,ev)<2) continue;
    sscanf(line,"%*d %*s %d %d",&arg1,&arg2); sscanf(line,"%*d %*s %127s",sarg); snprintf(last_ev,sizeof last_ev,"%ld %s %d %d",when,ev,arg1,arg2);
    /* advance audio to `when` (ms), pumping the decoder like a thread would */
    while(t_ms<when){ uint32_t oc_h0=0,oc_ls=0,oc_le=0,oc_g; int oc_loop=0, oc_np=1; app_oc_piece_t oc_pc[2]; memset(oc_pc,0,sizeof oc_pc);
      if(a->sim_push.on) app_sim_push(a,(int64_t)rendered*1000000/MDJ_OUT_RATE,rendered);       /* PUSH: the reads up to this block (test player 6b) */
      if(a->sim_jf.n) app_sim_jogfile(a,(int64_t)rendered*1000000/MDJ_OUT_RATE);             /* JOGFILE: the trace's reads up to this block (test player 6c) */
      pthread_mutex_lock(&a->mx); oc_g=a->oc_gen; uint32_t oc_j=0; if(a->deck){ mdj_deck_t*od=a->deck; oc_h0=mdj_deck_heard_pos(od); oc_loop=od->loop_active&&od->loop_out!=MDJ_NOCUE; oc_ls=od->loop_in; oc_le=od->loop_out; oc_j=od->jump_gen; }
      if(a->deck){ uint32_t p0=mdj_pos(a->deck); int plain=a->deck->clk.playing&&a->deck->clk.rate_q32==((int64_t)1<<32)&&(a->deck->clk.pos&0xffffffffu)==0&&!a->deck->loop_active&&!a->deck->master_tempo&&!a->deck->reverse
                 &&!a->deck->touched&&!a->deck->coast&&!a->deck->tb&&a->deck->nudge_q16==0&&a->deck->jog_vel_q16==65536&&a->deck->ramp_dir==0
                 &&!a->deck->clk.edge&&!a->deck->clk.edge_in&&!a->deck->stut_zero&&!a->deck->stut_fade&&!a->deck->dip_hlen&&!a->deck->dip_in;   /* integer position, no jog activity or
                                                                   * brake/start ramp (they change the rate inside the render), and since test player 6f2 no silent stop holding or fading back in
                                                                   * (a gain), since 6g no PLAY's zero or CUE's fade after the CDJ's pause loop, since 6h no loop dip's hold or fade-in (SLIP's
                                                                   * return from a loop): output must equal the decode sample for sample */
        uint32_t n=mdj_deck_render(a->deck,buf,sp); if(n<sp) memset(buf+n*2,0,(sp-n)*4);
        if(a->fr.on) __atomic_store_n(&g_fr_au.renders,g_fr_au.renders+1,__ATOMIC_RELAXED);   /* (the per-frame record: the sim's render loop stands in for the audio thread) */
        if(ref&&plain&&n==sp&&p0+sp<=(uint32_t)refn){ for(uint32_t i=0;i<sp;i++) if(buf[i*2]!=ref[(p0+i)*2]||buf[i*2+1]!=ref[(p0+i)*2+1]){ if(ref_bad++<3){ const int16_t*rf=mdj_pcm_frame(&a->win,p0+i); fprintf(stderr,"sim self-check: mismatch at frame %u (out %d,%d ring %d,%d ref %d,%d) window [%u,%u) rate %lld pos %lld\n",p0+i,buf[i*2],buf[i*2+1],rf[0],rf[1],ref[(p0+i)*2],ref[(p0+i)*2+1],a->win.base,a->win.base+a->win.len,(long long)a->deck->clk.rate_q32,(long long)a->deck->clk.pos); } break; } } }
      else memset(buf,0,sp*4);
      if(a->deck){ oc_np=app_oc_period(a->deck,oc_h0,sp,a->deck->jump_gen!=oc_j||a->deck->jump_gen!=a->oc_last_jump,oc_pc); a->oc_last_jump=a->deck->jump_gen; } else oc_pc[0].n=sp;
      pthread_mutex_unlock(&a->mx);
      app_oc_record(&a->oc,oc_pc,oc_np,sp,oc_loop,oc_ls,oc_le,oc_g);
      if(blk_tr) for(int i=0,r=0;i<oc_np;r+=(int)oc_pc[i].n,i++) fprintf(stderr,"sim: block %u from %u n %u sf %d loop %d %u %u\n",rendered+(uint32_t)r,oc_pc[i].h0,oc_pc[i].n,oc_pc[i].sf,oc_loop,oc_ls,oc_le);
      fwrite(buf,4,sp,a->sim_out); rendered+=sp; t_ms=(int64_t)rendered*1000/MDJ_OUT_RATE;                     /* the DAC's clock, whatever the source rate */
      if(t_ms*1000<a->sim_jf.end){ pthread_mutex_lock(&a->mx); mdj_deck_t*bd=a->deck;                           /* JOGFILE: the frame heard after each block, and the deck's state */
        if(bd) fprintf(stderr,"sim: bs %lld %u %d %d %d %d %d\n",(long long)((int64_t)rendered*1000000/MDJ_OUT_RATE-a->sim_jf.t0),mdj_deck_heard_pos(bd),bd->touched,bd->coast,bd->tb,bd->ramp_dir,bd->clk.playing);
        pthread_mutex_unlock(&a->mx); }
      if(pfps&&t_ms>=pnext){ pnext+=1000/pfps; a->sim_fr_t=(int64_t)t_ms*1000; app_draw(a,&pf); mdj_fb_flip(&pf); pbad+=!app_fb_shows(&pf); if(a->fr.on) app_fr_end(a,&pf); }   /* MDJ_SIM_FPS: a frame to the
                                                                                    * model of fb0; with FRAMEREC its record, on the sim's clock (test player 6f) */
      if(a->have_track&&a->win.underruns!=last_under){ if(!a->stick_present&&!a->track_remote) a->under_offline+=a->win.underruns-last_under; if(getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: underrun #%d at %lld ms (last event: %s) pos %u window [%u,%u) want %u pin %u playing %d loop %d slip %d rev %d mt %d\n",a->win.underruns,(long long)t_ms,last_ev,a->deck?mdj_pos(a->deck):0,a->win.base,a->win.base+a->win.len,a->win.want,a->win.pin,a->deck?a->deck->clk.playing:0,a->deck?a->deck->loop_active:0,a->deck?a->deck->slipping:0,a->deck?a->deck->reverse:0,a->deck?a->deck->master_tempo:0); last_under=a->win.underruns; } if(a->jog.kind!=MDJ_JOG_NONE&&(int64_t)t_ms*1000-a->last_jog_us>=40000){ a->last_jog_us=(int64_t)t_ms*1000; app_jog(a,a->last_jog_us); } for(int i=0;i<6;i++) if(a->have_track&&!app_dec_step(a)) break;
      if(a->deck){ uint32_t sn=a->deck->clk.stops; if(st_gen!=a->oc_gen){ st_gen=a->oc_gen; st_seen=0; }   /* (a new deck counts from 0) */
        if(sn!=st_seen){ a->sim_stops+=sn-st_seen; if(!a->stick_present&&!a->track_remote) a->sim_stops_off+=sn-st_seen; st_seen=sn; if(getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: silent stop at %lld ms (last event: %s) pos %u window [%u,%u) rev %d\n",(long long)t_ms,last_ev,mdj_pos(a->deck),a->win.base,a->win.base+a->win.len,a->deck->clk.rate_q32<0); } }   /* (the silent stop's
                                                                                    * held renders, test player 6f2: as the underruns above) */
      if(a->have_track&&a->win.copies!=sim_copies){ if(a->win.copies>sim_copies&&getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: a pre-roll copied into the window at %lld ms: [%u,%u)\n",(long long)t_ms,a->win.base,a->win.base+a->win.len);
        sim_copies=a->win.copies; }                                                /* (test player 6f: a far jump onto a pre-roll; a load starts the count again) */
      if(!a->stick_present&&!a->track_remote&&a->deck&&a->win.underruns>a->under_at_gone){ pthread_mutex_lock(&a->mx); if(a->deck->clk.playing){ a->deck->clk.playing=0; if(!a->deck->slip_paused){ a->deck->ramp_dir=0; a->deck->ramp_q16=65536; } app_toast(a,"USB REMOVED: PAUSED"); } pthread_mutex_unlock(&a->mx); }
      if(app_track_ended(a)){ last_under=0; for(int i=0;i<100;i++) if(!mdj_pcm_fill_step(&a->win)) break; }   /* CONTINUE: the next track, with the decoder's head start */
      if(a->sim_net){ int64_t due=rt0+(int64_t)rendered*1000000/MDJ_OUT_RATE, w=due-now_us(); if(w>0) usleep((useconds_t)w); a->sim_now_us=now_us(); }   /* --net: rendered time in step with the wall clock; the block just rendered is "heard" now */
      else a->sim_now_us=(rendered<stall_to?(int64_t)stall_to*1000/MDJ_OUT_RATE:t_ms)*1000;  /* a STALL's catch-up writes: all at the end of the stall */
      mdj_oc_written(&a->oc,oc_q-jitter_fr,0,a->sim_now_us); jitter_fr=0;                   /* (no period in hand: the next block is rendered after this pass) */
      app_sync_step(a,a->sim_now_us);                                                                           /* the sync on the sim's clock (the PEER events drive its Pro DJ Link player) */
      if(a->sim_drain_block) app_input_drain(a); }                                  /* MDJ_SIM_DRAIN=block: the main loop's pass over the reader's mailbox once a block (FINDINGS Addendum 78 §1) */
    uint32_t ecf[MDJ_PCM_NCUE]; int enc=-1, enb=0;                                /* HOT, MEM, MEMDEL: the pre-rolls registered after the event's lock
                                                                                    * (mdj_pcm_set_cues allocates: player-1, as app_input_drain does) */
    pthread_mutex_lock(&a->mx); mdj_deck_t*d=a->deck;
    if(!strcmp(ev,"END")){ pthread_mutex_unlock(&a->mx); break; }
    else if(!strcmp(ev,"LOAD")){ pthread_mutex_unlock(&a->mx); mdj_lib_t*L=app_lib(a); const mdj_track_t*t=0; for(uint32_t i=0;i<L->n;i++) if(L->t[i].id==(uint32_t)arg1){ t=&L->t[i]; break; }
      if(t){ int r=app_load_track(a,t,a->browse_remote); if(r==0) last_under=0; fprintf(stderr,"sim: LOAD %d -> '%s' / '%s' (artwork %s)%s: %s\n",arg1,t->title,t->artist,a->meta.has_art?"yes":"no",a->browse_remote?" from the LINK player":"",r==0?"ok":r==1?"refused (LOAD LOCK, playing)":r==-2?"refused (format or rate), the playing track stays":"FAILED"); if(r==0) for(int i=0;i<100;i++) if(!mdj_pcm_fill_step(&a->win)) break; } else fprintf(stderr,"sim: LOAD %d: no such track%s\n",arg1,a->browse_remote?" on the LINK player":"");   /* the decoder thread's head start (~2.6 s) before anyone can press PLAY */
      pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"TRACK")){ pthread_mutex_unlock(&a->mx); char tp[300]; snprintf(tp,sizeof tp,"%s/%s",a->shots?a->shots:".",sarg);   /* TRACK name (test player 6f,
                                                                                    * DECISIONS Q211): the file beside the shots loaded with no analysis, as a --track session's
                                                                                    * (its log line the load's); a file that is not there: the track unloaded, none loaded */
      if(!app_load_files(a,tp,0,0,0)){ last_under=0; for(int i=0;i<100;i++) if(!mdj_pcm_fill_step(&a->win)) break; } pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"LINK")){ pthread_mutex_unlock(&a->mx); int r=app_link_browse(a); fprintf(stderr,"sim: LINK -> %s (%u tracks)\n",r==0?"browsing the other player's stick":"not available",a->have_rlib?a->rlib.n:0); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"UNLINK")){ app_link_leave(a); }
    /* STALL n: the player stalls n periods, its main loop and the audio both (a host or a page-in stall: Addendum 56 §5) — the clock
     * runs on with no pass of the main loop and nothing written; then the audio writes the periods it owes back to back, the main loop
     * passing between the writes, all at the stall's end: the output clock's estimate falls behind by the stall and then jumps forward
     * a period a write, as run #11's session showed. The audio itself is the same (the self-check holds). Sim only, not with --net. */
    else if(!strcmp(ev,"STALL")){ if(arg1>0&&!a->sim_net){ stall_to=rendered+(uint32_t)arg1*sp; if(getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: stall of %d period(s) at %lld ms: the main loop and the audio stop, then catch up\n",arg1,(long long)t_ms); } }
    /* JITTER us: the next publication of the output clock puts the DAC us further along (a DELAY read a fraction of a period off),
     * the ones after it back where they belong. Sim only, not with --net. */
    else if(!strcmp(ev,"JITTER")){ if(arg1>0&&!a->sim_net){ jitter_fr=(int64_t)arg1*MDJ_OUT_RATE/1000000; if(getenv("MDJ_SIM_TRACE")) fprintf(stderr,"sim: jitter of %d us at %lld ms: the next estimate of the DAC is that far ahead\n",arg1,(long long)t_ms); } }
    /* POSTLATE us: the next pass's beat posts land that long after its decision, the beat thread running meanwhile (it may send the beat
     * the decision drops or posts again); SLOWPASS us: the next pass's beat decision that long after its start, the thread running
     * meanwhile (the clock is read again for it). Review F17. Sim only, not with --net. */
    else if(!strcmp(ev,"POSTLATE")||!strcmp(ev,"SLOWPASS")){ if(arg1>0&&!a->sim_net){ if(ev[0]=='P') a->sim_postlate=arg1; else a->sim_slow=arg1; } }
    else if(!strcmp(ev,"RAM")){ pthread_mutex_unlock(&a->mx); app_ram_report(sarg); pthread_mutex_lock(&a->mx); d=a->deck; }   /* (Addendum 54) */
    else if(!strcmp(ev,"FRAMES")){ if(pfps){ app_frames_log(&pf,&pf0,pbad); pf0=pf; pbad=0; } }                     /* MDJ_SIM_FPS: the flips since the last FRAMES */
    else if(!strcmp(ev,"LEDS")){ app_led_state(a); fprintf(stderr,"sim: leds 0x%06x\n",(unsigned)a->out.want); }   /* (under the lock, as the device's app_leds) */   /* the LEDs the state asks for (the unit type's map) */
    else if(!strcmp(ev,"SHOT")){ pthread_mutex_unlock(&a->mx); app_draw(a,&fb); char path[300]; snprintf(path,sizeof path,"%s/%s",a->shots?a->shots:".",sarg); if(app_ppm_write(path,&fb)==0) shots++; pthread_mutex_lock(&a->mx); d=a->deck; }   /* (the file written
                                                                                    * with the lock let go: stdio's FILE is the allocator's, player-1) */
    else if(!strcmp(ev,"MYSETTINGS")){ pthread_mutex_unlock(&a->mx); app_rb_settings(a,1); pthread_mutex_lock(&a->mx); }
    else if(!strcmp(ev,"BUTTONS")){ pthread_mutex_unlock(&a->mx);   /* BUTTONS shift eject ms (1 = pressed): raw /dev/keyb records at 500 Hz through the
                                                                       real decode + input handler, the GPIO fields at the driver's active-low LEVELS (Addendum 42) */
      int ms=0; sscanf(line,"%*d %*s %*d %*d %d",&ms); uint8_t r[MDJ_KEYB_REC];
      for(int k=0;k*2<=ms&&!a->handover;k++){ memset(r,0,sizeof r); memset(r,0xff,12); r[30]=(uint8_t)!arg2; r[32]=(uint8_t)!arg1;   /* (the ladder words idle: 0xFFFFFFFF, Addendum 58) */
        app_sim_read(a,r,(int64_t)when*1000+(int64_t)k*2000,2000); }
      app_sim_read_end(a); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"LADDER")){ pthread_mutex_unlock(&a->mx);   /* LADDER bank adc ms [shift] (Addendum 58): a button of ladder bank 0-2 down at that reading for ms, then released — raw
                                                                       records at 500 Hz through the real decode + input handler, the other banks idle (0xFFFFFFFF), EJECT up. ms < 0: one
                                                                       record, the button left down while the audio runs on (a later LADDER lets it go). SHIFT up, or with shift 1 held in
                                                                       every record of the event (an event after it lets go) */
      int ms=0, sh=0; sscanf(line,"%*d %*s %*d %*d %d %d",&ms,&sh); int hold=ms<0; if(hold) ms=-2; uint8_t r[MDJ_KEYB_REC];
      for(int k=0;k*2<=ms+2&&!a->handover;k++){ memset(r,0,sizeof r); memset(r,0xff,12); r[30]=1; r[32]=sh!=1;
        if((hold||k*2<=ms)&&arg1>=0&&arg1<3){ uint8_t*q=r+4*arg1; q[0]=(uint8_t)arg2; q[1]=(uint8_t)(arg2>>8); q[2]=(uint8_t)arg1; q[3]=0; }   /* (bank<<16)|adc, little-endian as the driver writes it */
        app_sim_read(a,r,(int64_t)when*1000+(int64_t)k*2000,2000); }
      app_sim_read_end(a); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"DELTAS")){ pthread_mutex_unlock(&a->mx);   /* DELTAS rotary jog [touched]: one raw record with that BROWSE turn and jog turn (untouched, or the touch line's
                                                                       level: test player 6a), through the real decode + input handler (BROWSE_DIR=, JOG_DIR=); the ladders idle, SHIFT and EJECT up */
      int tl=0; sscanf(line,"%*d %*s %*d %*d %d",&tl);
      uint8_t r[MDJ_KEYB_REC]; memset(r,0,sizeof r); memset(r,0xff,12); r[30]=1; r[32]=1; r[16]=(uint8_t)arg1; r[17]=(uint8_t)(arg1>>8); r[41]=(uint8_t)arg2; r[42]=(uint8_t)(arg2>>8); r[34]=(uint8_t)(tl!=0);
      app_sim_read(a,r,(int64_t)when*1000,2000); app_sim_read_end(a); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"PUSH")){ int tl=0; sscanf(line,"%*d %*s %*d %*d %d",&tl);   /* PUSH dps ms [touched] (test player 6b): the jog read by read as the render goes on (app_sim_push) */
      a->sim_push.on=arg2>0; a->sim_push.dps=arg1; a->sim_push.ms=arg2; a->sim_push.touched=tl; a->sim_push.t0=(int64_t)when*1000; a->sim_push.next=a->sim_push.t0+1000;
      a->sim_push.end=a->sim_push.t0+(int64_t)arg2*1000+150000; a->sim_push.done=0; a->sim_push.h0=d?mdj_deck_heard_pos(d):0; a->sim_push.r0=rendered; a->sim_push.n0=d?d->nudge.now:0; }
    else if(!strcmp(ev,"JOGFILE")){   /* JOGFILE name (test player 6c): the jog trace in the file beside the shots, "t_us,counts,touch[,playing]" a line (tests/backspin_check.py
                                         writes them), read by read from now on (app_sim_jogfile); the frame heard logged until 2.5 s after its last read */
      pthread_mutex_unlock(&a->mx);                                                   /* (read with the lock let go: player-1) */
      char jp[300]; snprintf(jp,sizeof jp,"%s/%s",a->shots?a->shots:".",sarg); FILE*f=fopen(jp,"r"); int cap=0; char ln[128]; int tu,cn,tl,pl;
      free(a->sim_jf.r); memset(&a->sim_jf,0,sizeof a->sim_jf);
      while(f&&fgets(ln,sizeof ln,f)){ pl=1; if(sscanf(ln,"%d,%d,%d,%d",&tu,&cn,&tl,&pl)<3) continue;
        if(a->sim_jf.n==cap){ cap=cap?cap*2:4096; void*b=realloc(a->sim_jf.r,(size_t)cap*sizeof *a->sim_jf.r); if(!b) break; a->sim_jf.r=b; }
        struct mdj_jf_rd*e=&a->sim_jf.r[a->sim_jf.n++]; e->t=tu; e->c=cn; e->tl=(uint8_t)(tl!=0); e->pl=(uint8_t)(pl!=0); }
      if(f) fclose(f);
      if(a->sim_jf.n){ a->sim_jf.t0=(int64_t)when*1000; a->sim_jf.end=a->sim_jf.t0+a->sim_jf.r[a->sim_jf.n-1].t+2500000; }
      fprintf(stderr,"sim: jogfile %s: %d reads\n",sarg,a->sim_jf.n); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"KNOB")){ pthread_mutex_unlock(&a->mx);   /* KNOB k0 k1 k2 (test player 6c): the three knob bytes from now on, one record read with them (no button, no turn) */
      int k2=0; sscanf(line,"%*d %*s %*d %*d %d",&k2); a->sim_knob[0]=(uint8_t)arg1; a->sim_knob[1]=(uint8_t)arg2; a->sim_knob[2]=(uint8_t)k2;
      uint8_t r[MDJ_KEYB_REC]; memset(r,0,sizeof r); memset(r,0xff,12); r[30]=1; r[32]=1; app_sim_read(a,r,(int64_t)when*1000,2000); app_sim_read_end(a); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"KNOBCAL")||!strcmp(ev,"KNOBCALGONE")){ pthread_mutex_unlock(&a->mx);   /* the knob's calibration file (test player 6c): KNOBCAL text writes the rest
                                                                       of the line into it beside the shots (a comment off), KNOBCALGONE removes it; then the main loop's look (app_knob_poll) */
      char kp[300]; snprintf(kp,sizeof kp,"%s/mdj_knobcal",a->shots?a->shots:".");
      if(ev[7]=='G') unlink(kp); else { const char*c=strstr(line,"KNOBCAL")+7; if(*c==' ') c++; const char*h=strstr(c," #"); size_t k=h?(size_t)(h-c):strlen(c); FILE*f=fopen(kp,"wb"); if(f){ fwrite(c,1,k,f); fclose(f); } }
      app_knob_poll(a,kp); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"XRUN")){ pthread_mutex_unlock(&a->mx);   /* XRUN (test player 6c): an xrun while the outputs are live, as the audio thread counts it at the
                                                                       settings' geometry, then the main loop's self-tuning (app_audio_step); a step-up's reopen taken at once */
      if(a->au_periods_now<=0) a->au_periods_now=a->set.audio_periods; a->au_xrun_seq++; app_audio_step(a,a->sim_now_us);
      if(a->au_periods_want>0){ a->au_periods_now=a->au_periods_want; a->au_periods_want=0; } pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"JOGREC")){ a->sim_jogrec=arg1!=0; }                        /* JOGREC 1/0: the jog recorder's flag file there or gone (test player 6a; acted on after the event) */
    else if(!strcmp(ev,"FRAMEREC")){ a->sim_framerec=arg1!=0; }                    /* FRAMEREC 1/0: the per-frame record's flag file there or gone (test player 6f; acted on after the
                                                                                    * event: the file beside the shots; its frames those MDJ_SIM_FPS draws) */
    else if(!strcmp(ev,"URGENCY")||!strcmp(ev,"URGENCYGONE")){ pthread_mutex_unlock(&a->mx);   /* the urgency rule's file (test player 6f): URGENCY text writes the rest of the
                                                                       line into it beside the shots (a comment off), URGENCYGONE removes it; then the main loop's look (app_urgency_poll) */
      char up[300]; snprintf(up,sizeof up,"%s/mdj_urgency",a->shots?a->shots:".");
      if(ev[7]=='G') unlink(up); else { const char*c=strstr(line,"URGENCY")+7; if(*c==' ') c++; const char*h=strstr(c," #"); size_t k=h?(size_t)(h-c):strlen(c); FILE*f=fopen(up,"wb"); if(f){ fwrite(c,1,k,f); fclose(f); } }
      app_urgency_poll(a,up); fprintf(stderr,"sim: urgency rule %c, letter %c\n","UABN"[a->urg_rule],a->urg_letter?a->urg_letter:'-'); pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"USB")){ pthread_mutex_unlock(&a->mx);                                                     /* USB 0 = stick pulled, USB 1 = stick back (Addendum 35) */
      if(arg1){ a->sim_usb_absent=0; int r=app_mount_stick(a); if(!a->stick_present){ a->stick_present=1; a->meta.no_usb=0; if(a->have_track&&a->mp3.offline){ a->mp3_reopen=1; app_toast(a,"USB READY"); } }   /* (--track sessions have no library to mount) */
        fprintf(stderr,"sim: USB 1 -> %s (library %u tracks, track %s)\n",r>0?"mounted":"no library",a->lib.n,a->have_track?(a->mp3_reopen?"reopen requested":"not offline"):"none"); }
      else { a->sim_usb_absent=1; app_stick_gone(a); fprintf(stderr,"sim: USB 0 -> removed (window [%u,%u), pos %u)\n",a->win.base,a->win.base+a->win.len,a->deck?mdj_pos(a->deck):0); }
      pthread_mutex_lock(&a->mx); d=a->deck; }
    else if(!strcmp(ev,"SCREEN")){ a->screen=!strcmp(sarg,"browse")?SCREEN_BROWSE:SCREEN_DECK; }                  /* the browser screen, as the BROWSE encoder / BACK would */
    else if(!strcmp(ev,"ROTARY")){ if(app_have_lib(a)){ a->screen=SCREEN_BROWSE; if(arg2) mdj_browse_jump_letter(&a->br,app_lib(a),arg1>0?1:-1); else mdj_browse_move(&a->br,app_lib(a),arg1); } }
    else if(!strcmp(ev,"SORT")){ if(app_have_lib(a)&&a->br.mode!=1){ a->br.sort=(a->br.sort+1)%MDJ_SORT_N; if(a->br.mode==0){ mdj_lib_sort(app_lib(a),a->br.sort); a->br.sel=0; a->br.top=0; } } }
    else if(!strcmp(ev,"PLAYLISTS")){ if(app_have_lib(a)) mdj_browse_open_playlists(&a->br); a->screen=SCREEN_BROWSE; }
    else if(!strcmp(ev,"OPEN")){ if(app_have_lib(a)&&a->br.mode==1) fprintf(stderr,"sim: OPEN -> %s\n",app_browse_open(a)?"playlist opened":"no playlist there"); }   /* (the device's BROWSE: the same helper) */
    else if(!strcmp(ev,"PITCHRANGE")){ a->range_i=arg1&3; app_setting_changed(a); }
    else if(!strcmp(ev,"LOADLOCK")){ a->set.load_lock=!!arg1; mdj_settings_touch(&a->set,now_us()); }
    else if(!strcmp(ev,"PLAYMODE")){ a->set.play_mode=!!arg1; mdj_settings_touch(&a->set,now_us()); }                   /* 0 continue, 1 single */
    else if(!strcmp(ev,"BRAKE")){ a->set.brake_ms=arg1; a->set.start_ms=arg2; mdj_settings_touch(&a->set,now_us()); pthread_mutex_unlock(&a->mx); app_push_settings(a); pthread_mutex_lock(&a->mx); }
    else if(!strcmp(ev,"VSA")){ a->set.vsa_mode=arg1; mdj_settings_touch(&a->set,now_us()); pthread_mutex_unlock(&a->mx); app_push_settings(a); pthread_mutex_lock(&a->mx); }
    else if(!strcmp(ev,"ZOOMSET")){ a->zoom_i=arg1%MDJ_ZOOM_N; app_setting_changed(a); }
    else if(!strcmp(ev,"MYSETTINGS_SAVE")){ mdj_myset_t ms; app_settings_to_myset(a,&ms); pthread_mutex_unlock(&a->mx); char pd[300]; snprintf(pd,sizeof pd,"%s/PIONEER",a->stick); mkdir(pd,0755); int ok=mdj_myset_save(&ms,a->stick); fprintf(stderr,"my settings: wrote PIONEER/MYSETTING*.DAT (%d/3)\n",(ok&1)+((ok>>1)&1)+((ok>>2)&1)); pthread_mutex_lock(&a->mx); d=a->deck; }   /* (written with the lock let go: player-1) */
    else if(d){
      if(!strcmp(ev,"PLAY")){ int was=d->clk.playing; mdj_play_pause(d); if(!was&&d->clk.playing) app_sync_align(a); } else if(!strcmp(ev,"CUE_DOWN")) mdj_cue_press(d); else if(!strcmp(ev,"CUE_UP")) mdj_cue_release(d);
      else if(!strcmp(ev,"HOT")){ int n=app_pad_logical(a,arg1); if(n>=0){ int was=d->hot[n]!=MDJ_NOCUE; mdj_hot_press(d,n,arg2); int is=d->hot[n]!=MDJ_NOCUE; if(was!=is){ enc=app_cue_frames(a,ecf,&enb); fprintf(stderr,"sim: hot cue %c %s (button %d, bank %s)\n",'A'+n,is?"set":"deleted",arg1+1,a->hot_bank?"E-H":"A-D"); } } else fprintf(stderr,"sim: HOT %d ignored, this unit has %d pads\n",arg1,a->npads?a->npads:8); }   /* HOT = the physical button, through the bank */
      else if(!strcmp(ev,"HOT_UP")){ int n=app_pad_logical(a,arg1); if(n>=0) mdj_hot_release(d,n); }
      else if(!strcmp(ev,"BANK")){ pthread_mutex_unlock(&a->mx); app_bank_toggle(a); pthread_mutex_lock(&a->mx); d=a->deck; }   /* what a bare SHIFT tap does on the unit (the BUTTONS event drives the real tap logic) */
      else if(!strcmp(ev,"LOOP")) mdj_auto_loop(d,arg1); else if(!strcmp(ev,"LOOP_EXIT")) mdj_loop_exit(d);
      else if(!strcmp(ev,"SLIP")) mdj_slip_set(d,arg1); else if(!strcmp(ev,"QUANT")) d->quantize=arg1; else if(!strcmp(ev,"MT")) mdj_master_tempo(d,arg1);
      else if(!strcmp(ev,"PITCH")){ a->fader_q16=65536+(int32_t)((int64_t)arg1*65536/100); a->pitch_q16=mdj_sync_fader(&a->sync,a->fader_q16,app_range_q16(a)); d->clk.pitch_q16=a->pitch_q16; mdj_clock_update_rate(&d->clk); }
      else if(!strcmp(ev,"SYNC")) app_sync_press(a); else if(!strcmp(ev,"MASTER")) app_master_press(a);
      else if(!strcmp(ev,"KEYSHIFT")) app_key_shift(a,arg1-d->key_shift); else if(!strcmp(ev,"KEYSYNC")){ if(!!arg1!=a->key_sync) app_key_sync_toggle(a); }
      else if(a->sim_net&&!strncmp(ev,"PEER",4)) fprintf(stderr,"sim: %s ignored: with --net the other players are real\n",ev);
      else if(!strcmp(ev,"PEER")){ /* PEER bpm100 origin_ms playing master [key] [key_shift]: the sim's Pro DJ Link player (app_sim_peer_step): its track's tempo
                                      (0: no track), the sim-clock time its beat grid starts at (< 0: no grid, no beats), whether it plays, whether it says it is master
                                      (set directly: a MASTER press with nobody else master, or a release), its key (mdj_keyname.h index, -1 none) and key shift */
        int pl=0,ma=0,key=-1,ks=0; sscanf(line,"%*d %*s %*d %*d %d %d %d %d",&pl,&ma,&key,&ks); int64_t now=a->sim_now_us;
        if(!a->sp.alive){ a->sp.mh=0xff; a->sp.master=0; a->sp.sync=0; } a->sp.alive=1; a->sp.bpm100=arg1>0?(uint32_t)arg1:0; a->sp.grid=arg2>=0; a->sp.origin_us=(int64_t)arg2*1000; a->sp.playing=pl&&arg1>0;
        a->sp.key=(int8_t)key; a->sp.key_shift=(int8_t)ks; a->sp.beat_k=INT64_MIN; if(!!ma!=a->sp.master){ a->sp.master=!!ma; a->sp.mh=0xff; }
        a->sp.status_us=0; app_sim_peer_step(a,now); }                                                          /* its status (and its last beat) at once */
      else if(!strcmp(ev,"PEERREQ")){ if(a->sp.alive){ fprintf(stderr,"sim: peer: MASTER pressed: asks player %u for it\n",a->sync.my_num); mdj_sync_req_rx(&a->sync,a->sp.num,a->sim_now_us); } }   /* its MASTER button while we are master */
      else if(!strcmp(ev,"PEERCTL")){ int cmd=(int)strtol(sarg,0,0); int was_m=a->sync.master,was_s=a->sync.sync,ho=a->sync.handovers; fprintf(stderr,"sim: a mixer sends sync control 0x%02x\n",cmd);   /* a DJM's touch screen: 0x10 SYNC on, 0x20 off, 0x01 become master */
        mdj_sync_ctl_rx(&a->sync,(uint8_t)cmd,a->sim_now_us); app_sync_role(a,was_m,was_s,a->sync.handovers!=ho,"sync control"); app_sync_ctl_log(a); }
      else if(!strcmp(ev,"PEERSYNC")){ a->sp.sync=!!arg1; a->sp.status_us=0; app_sim_peer_step(a,a->sim_now_us); }
      else if(!strcmp(ev,"PEERGONE")){ a->sp.alive=0; fprintf(stderr,"sim: peer: falls silent\n"); }
      else if(!strcmp(ev,"TRACE")){}                                                                          /* nothing: a point for the MDJ_SIM_TRACE line */
      else if(!strcmp(ev,"JOG")){ mdj_jog(d,(int16_t)arg1,2000,arg2); mdj_deck_nudge_read(d,arg1,2000); }   /* (a 2 ms read: the jog model and, since
                                                                                    * test player 6b, the nudge) */
      else if(!strcmp(ev,"TOUCH")){ mdj_jog(d,0,2000,arg1); mdj_deck_nudge_read(d,0,2000); }
      else if(!strcmp(ev,"CALL")) mdj_mem_call(d,arg1); else if(!strcmp(ev,"ZOOM")){ a->zoom_i=(a->zoom_i+1)%MDJ_ZOOM_N; app_setting_changed(a); } else if(!strcmp(ev,"WAVE")) app_wave_toggle(a); else if(!strcmp(ev,"TIME")){ a->elapsed=!a->elapsed; app_setting_changed(a); }
      else if(!strcmp(ev,"SEEK")) mdj_deck_search(d,(uint32_t)((int64_t)arg1*a->rate/1000));
      else if(!strcmp(ev,"REV")) mdj_reverse(d,arg1); else if(!strcmp(ev,"JUMP")) mdj_beat_jump(d,arg1); else if(!strcmp(ev,"BEATLOOP")) mdj_beat_loop(d); else if(!strcmp(ev,"LOOPSIZE")) mdj_beat_loop_size(d,arg1);
      else if(!strcmp(ev,"MEM")){ mdj_mem_store(d); enc=app_cue_frames(a,ecf,&enb); } else if(!strcmp(ev,"MEMDEL")){ mdj_mem_delete(d); enc=app_cue_frames(a,ecf,&enb); }
      else if(!strcmp(ev,"SAVE")){ pthread_mutex_unlock(&a->mx); app_save_cues(a,(int64_t)t_ms*1000); pthread_mutex_lock(&a->mx); }
      else fprintf(stderr,"sim: unknown event %s\n",ev); }
    if(a->deck&&getenv("MDJ_SIM_TRACE")){ uint16_t tb=0; uint8_t tbe=0; if(a->deck->grid.n) mdj_grid_phase_q16(&a->deck->grid,mdj_pos(a->deck),&tb,&tbe,a->rate);
      fprintf(stderr,"sim: ev %ld %s %d %d -> pos %u playing %d loop %d [%u,%u) slip %d slipping %d shadow %u rev %d cue %u pitch %d sync %d master %d key %d bpm %u err %d locked %d num %u mh %d req %u want %d peer_master %d peer_mh %d\n",when,ev,arg1,arg2,mdj_pos(a->deck),a->deck->clk.playing,a->deck->loop_active,a->deck->loop_in,a->deck->loop_out,a->deck->slip,a->deck->slipping,(uint32_t)(a->deck->slip_pos>>32),a->deck->reverse,a->deck->cue,a->deck->clk.pitch_q16,a->sync.sync,a->sync.master,a->deck->key_shift,tb,a->sync.err_q16,a->sync.locked,a->sync.my_num,a->sync.mh,a->sync.req_to,a->sync.sync_wanted,a->sp.master,a->sp.mh); }
    mdj_sync_touch(&a->sync);
    pthread_mutex_unlock(&a->mx);
    if(enc>=0) mdj_pcm_set_cues(&a->win,ecf,enc,enb);
    app_cue_tick(a,(int64_t)t_ms*1000);
    { char jp[300]; snprintf(jp,sizeof jp,"%s/mdj_jogrec.bin",a->shots?a->shots:"."); app_jogrec_poll(a,a->sim_jogrec,jp); }   /* the jog recorder (its file beside the shots) */
    { char fp[300]; snprintf(fp,sizeof fp,"%s/mdj_framerec.bin",a->shots?a->shots:"."); app_framerec_poll(a,a->sim_framerec,fp); }   /* the per-frame record (test player 6f) */
    if(a->handover) break; }                                                       /* the device would exit 42 here (Addendum 42) */
  if(a->handover) fprintf(stderr,"sim: handover to the stock app: %s (exit 42)\n",a->handover);
  fclose(sc); fclose(a->sim_out); char uo[48]="", so[48]=""; if(a->under_offline) snprintf(uo,sizeof uo," (%d while the USB was out)",a->under_offline);
  if(a->sim_stops_off) snprintf(so,sizeof so," (%u while the USB was out)",a->sim_stops_off);
  fprintf(stderr,"sim: %u frames (%.1f s) rendered, %d screenshots, %d window underruns%s, %u held by the silent stop%s%s%s\n",rendered,(double)rendered/MDJ_OUT_RATE,shots,a->under_total+(a->have_track?a->win.underruns:0),uo,a->sim_stops,so,ref?(ref_bad?", SELF-CHECK FAILED":", self-check ok"):"",mem_str());
  if(pfps) app_frames_log(&pf,&pf0,pbad); free(pf.map); free(pf.ram);
  a->sim_fb=0; free(ref); free(fb.mem); free(a->sim_jf.r); a->sim_jf.r=0; a->sim_jf.n=0; return a->handover?42:ref_bad?3:0;
}

/* The one exit path of the device player (Addendum 42): outputs muted, pending cues + settings written, the stick synced
 * and detached (the stock app mounts it itself on /tmp/0 and would find ours busy, then reload the whole USB stack), then
 * _exit — no joins, no frees: a thread stuck in a driver call must not turn a hand-over (42) into a hang, and freeing the
 * deck under the audio thread must not turn it into a crash code the checker would read as "restart the player". */
static void app_shutdown(app_t*a,int code,const char*why){
  a->run=0;
  pthread_mutex_lock(&a->mx); a->rd.stop=1; pthread_mutex_unlock(&a->mx);       /* the 1 ms reader acts on nothing from here (it checks under the lock; no join: FINDINGS Addendum 78 §1) */
  /* the hand-over is recorded before anything that can block or crash: the checker reads this file, not just the exit
   * code, so a shutdown that dies in the cue write or is killed by the watchdog in a stuck write or fsync still ends in the stock
   * app instead of a restarted player (reviewer finding B4) */
  if(code==42&&a->ho_path[0]){ int fd=open(a->ho_path,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd>=0){ char m[200]; int n=snprintf(m,sizeof m,"%s\n",why); if(write(fd,m,(size_t)(n<(int)sizeof m?n:(int)sizeof m-1))<0){} close(fd); } }
  app_au_take();                                                                 /* the audio thread's lines so far, before the exit's (mdj_aulog.h) */
  fprintf(stderr,"exit %d: %s\n",code,why);
  if(a->have_out) mdj_out_ext_mute(&a->out,1);
  if(code==42&&a->have_fb){ app_toast(a,"STARTING STOCK FIRMWARE"); app_draw(a,&a->fb); mdj_fb_flip(&a->fb); }
  mdj_fb_hand_back(&a->fb);                                                      /* two buffers: fb0 left on show, the driver's record agreeing, its mapping and node let go */
  if(a->have_fb) app_fb_log(a,1);                                                /* the copy's cost over this run */
  a->hb_last_us=0; app_heartbeat(a);                                             /* each slow step below gets a fresh minute */
  if(a->stick_present){
    pthread_mutex_lock(&a->mx); int pend=a->have_track&&a->deck&&a->deck->cue_gen!=a->saved_gen; pthread_mutex_unlock(&a->mx);
    if(pend) app_save_cues(a,now_us());
    a->hb_last_us=0; app_heartbeat(a);
    app_settings_flush(a);
    a->hb_last_us=0; app_heartbeat(a); }
  if(a->lj_running){ MDJ_LINK_SET(a->lj_cancel,1); for(int i=0;i<300&&MDJ_LINK_GET(a->lj_state)==LJ_BUSY;i++) usleep(10000); unlink(a->lj.path); }   /* a LINK library still loading: asked to stop, waited for at most 3 s (it ends with the process if it has not), its RAM copy removed */
  /* (no sync(), R8: the cue and settings writes above are fsync'd and the stick remounted read-only after each; the
   * detach below lets the kernel sync the stick when its last user goes) */
  if(path_is_mountpoint(a->stick)==1) umount2(a->stick,MNT_DETACH);
  if(a->hb_path[0]) unlink(a->hb_path);
  app_au_take();                                                                 /* and its last ones, if it got there (no join) */
  fflush(stdout); fflush(stderr); _exit(code);   /* not fflush(NULL): it takes every FILE's lock, and a thread reading a LINK file holds that one (second review, B) */
}

int main(int argc,char**argv){
  if(argc==2&&!strcmp(argv[1],"--ping")){ puts("mdj_player ping ok"); return 0; }   /* mdj_checker.sh's sanity check of an override: nothing touched */
  app_t*a=calloc(1,sizeof *a); a->run=1;
  /* priority inheritance on the deck lock: the SCHED_FIFO audio thread waits on it once per period, and whoever holds it
   * (main, or the niced decoder's caller) must not be preempted while it does (Addendum 51 review). musl 1.2.5 and the
   * 2.6.31 kernel's PI futexes support it; a refusal falls back to a plain mutex. */
  { pthread_mutexattr_t at; pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__)                             /* musl: a macro; glibc: an enum constant */
    pthread_mutexattr_setprotocol(&at,PTHREAD_PRIO_INHERIT);
#endif
    if(pthread_mutex_init(&a->mx,&at)!=0) pthread_mutex_init(&a->mx,0); pthread_mutexattr_destroy(&at); } a->pitch_q16=65536; a->t0_us=now_us(); a->ev_key=-1; mdj_rd_init(&a->rd); mdj_knob_cal_default(a->kcal);
  a->deck_snap=calloc(1,sizeof(mdj_deck_t));                                       /* the UI's copy of the deck (app_draw) */
  mdj_settings_defaults(&a->set); const char*settings_path=0;
  snprintf(a->stick,sizeof a->stick,"/tmp/0"); mdj_keymap_default(&a->km); int unit_km=0;
  mdj_input_idle(&a->in); a->prev=a->in;                                          /* no button down before the first record (Addendum 58 review F36:
                                                                                    * a zeroed record is bank 0 at ADC 0, so a key named there had an edge) */
  const char*keyb="/dev/keyb",*vfd="/dev/vfd",*fbdev="/dev/fb0",*tty0="/dev/tty0",*pcm=0,*pcm2=0,*sim_out=0,*sim_script=0,*t_mp3=0,*t_dat=0,*t_ext=0;
  for(int i=1;i<argc;i++){ if(!strcmp(argv[i],"--stick")&&i+1<argc) snprintf(a->stick,sizeof a->stick,"%s",argv[++i]);
    else if(!strcmp(argv[i],"--keyb")&&i+1<argc) keyb=argv[++i]; else if(!strcmp(argv[i],"--vfd")&&i+1<argc) vfd=argv[++i]; else if(!strcmp(argv[i],"--fb")&&i+1<argc) fbdev=argv[++i]; else if(!strcmp(argv[i],"--tty0")&&i+1<argc) tty0=argv[++i]; else if(!strcmp(argv[i],"--pcm")&&i+1<argc) pcm=argv[++i]; else if(!strcmp(argv[i],"--pcm2")&&i+1<argc) pcm2=argv[++i];
    else if(!strcmp(argv[i],"--sim")&&i+2<argc){ a->sim=1; sim_out=argv[++i]; sim_script=argv[++i]; struct stat so;   /* the sim's audio: a file, or /dev/null (char 1:3,
                                                                                    * which keeps nothing: the gate's sink), never an MTD or other memory device (G4) */
      if(stat(sim_out,&so)==0&&mdj_dev_forbidden(so.st_mode,so.st_rdev)&&!(S_ISCHR(so.st_mode)&&so.st_rdev==makedev(1,3))){ fprintf(stderr,"--sim %s: %s device %u:%u, an MTD or memory device: refused, nothing written to it\n",sim_out,S_ISBLK(so.st_mode)?"block":"char",(unsigned)major(so.st_rdev),(unsigned)minor(so.st_rdev)); return 2; } }
    else if(!strcmp(argv[i],"--shots")&&i+1<argc) a->shots=argv[++i];
    else if(!strcmp(argv[i],"--track")&&i+3<argc){ t_mp3=argv[++i]; t_dat=argv[++i]; t_ext=argv[++i]; } else if(!strcmp(argv[i],"--gapless")) a->set.trim_mode=MDJ_MP3_TRIM_GAPLESS;
    else if(!strcmp(argv[i],"--settings")&&i+1<argc) settings_path=argv[++i];
    else if(!strcmp(argv[i],"--save-cues")){ a->cue_write=1; a->sim_save_cues=1; }   /* sim: write-back on (a --track session), or allowed on a stick whose MDJ_READONLY and cue_write say so */
    else if(!strcmp(argv[i],"--mlock")) a->sim_mlock=1;                         /* sim only (Addendum 54); the device always pins */
    else if(!strcmp(argv[i],"--net")&&i+1<argc){ const char*sn=argv[++i]; if(a->link_open){ fprintf(stderr,"--net and --link-serve do not go together\n"); return 2; }   /* sim: Pro DJ Link on the network of the interface listed in
                                                                                   SYSNET (a directory holding an entry "eth0": a test namespace's), the sim paced to the wall clock (Addendum 55) */
      if(mdj_link_open(&a->link,MDJ_LINK_UDP,0,sn,0,"MDJ sim")!=0){ fprintf(stderr,"--net: udp %d: %s\n",MDJ_LINK_UDP,strerror(errno)); return 2; } a->link.no_ifconfig=1; a->link_open=1; a->sim_net=1; }
    else if(!strcmp(argv[i],"--jog")&&i+2<argc){ const char*jf=argv[++i]; int ut=(int)strtol(argv[++i],0,0); int fd=open(jf,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd<0) perror(jf); else if(mdj_fd_forbidden(fd,jf)){ close(fd); fd=-1; }   /* the frames' file: never an
                                                                                    * MTD or memory device (mdj_devguard.h, Addendum 58 review G4) */
      mdj_jog_attach(&a->jog,fd,ut); a->unit_type=ut; a->npads=mdj_unit_pads(ut); }
    else if(!strcmp(argv[i],"--unit")&&i+1<argc){ a->unit_type=(int)strtol(argv[++i],0,0); a->npads=mdj_unit_pads(a->unit_type); unit_km=1; if(a->jog.kind==MDJ_JOG_NONE) mdj_jog_attach(&a->jog,-1,a->unit_type); }   /* sim: behave as this unit (pads, jog display kind;
                                                                                    * its keymap defaults after the stick's file, as the device: below) */
    else if(!strcmp(argv[i],"--link-serve")&&i+2<argc){ const char*dir=argv[++i]; int port=atoi(argv[++i]); if(!a->link_open){ mdj_link_open(&a->link,0,(uint16_t)port,"/nonexistent",0x51A1,"MDJ sim"); a->link.no_ifconfig=1; a->link_open=1; }
      if(mdj_link_serve_start(&a->link,dir)==0){ mdj_link_serve_on(&a->link,1); a->link_serving=1; fprintf(stderr,"link: serving %s on tcp %d (sim)\n",dir,port); } else fprintf(stderr,"link: cannot serve %s on tcp %d\n",dir,port); }   /* sim: the other player's stick, served on loopback */
    else if(!strcmp(argv[i],"--link-peer")&&i+1<argc){ int port=atoi(argv[++i]); a->peer_ip=0x7f000001u; mdj_link_client_ip=a->peer_ip; mdj_link_client_port=(uint16_t)port; snprintf(a->peer_name,sizeof a->peer_name,"MDJ sim"); a->sim_link=1; a->peer_seen_us=now_us(); }   /* sim: where "/@link/..." paths go */
    else if(!strcmp(argv[i],"--audio")&&i+1<argc){ a->cli_rewind=-1; if(sscanf(argv[++i],"%d:%d:%d",&a->cli_period,&a->cli_periods,&a->cli_rewind)<2){ fprintf(stderr,"--audio PERIOD:PERIODS[:REWIND]\n"); return 2; } a->audio_cli=1; }   /* bring-up: this run's geometry (self-tuning off, nothing saved); re-applied after every settings load */
    else { fprintf(stderr,"unknown arg %s\n",argv[i]); return 2; } }
  a->settings_from_arg=settings_path!=0; if(settings_path) mdj_settings_load(&a->set,settings_path); app_apply_settings(a);
  mdj_sync_init(&a->sync,0); mdj_pl_init(&a->pl,"MDJ",a->set.player_number); a->pl_state_was=MDJ_PL_ST_OFF; a->sp.mh=0xff; a->bt.idx=INT64_MIN; mdj_fopen_hook=mdj_link_fopen_hook; a->fader_q16=65536;   /* the player number comes with the claim (Addendum 55) */
  if(a->sim&&a->sim_mlock){ if(mlockall(MCL_CURRENT|MCL_FUTURE)==0) fprintf(stderr,"mlock: on (MCL_CURRENT|MCL_FUTURE, as the device path pins after its threads start)\n"); else fprintf(stderr,"mlock: FAILED: %s\n",strerror(errno)); }
  if(a->sim){ if(!t_mp3) app_mount_stick(a); if(unit_km){ mdj_keymap_unit(&a->km,a->unit_type); mdj_led_unit(a->unit_type); a->km_unit=1; }   /* the device's order: MDJ_KEYMAP.txt at the mount, the unit type's defaults
                                                                                    * after it, before any track loads (Addendum 58 review F6) */
    if(t_mp3){ a->stick_present=1; if(app_load_files(a,t_mp3,t_dat,t_ext,0)==0) for(int i=0;i<100;i++) if(!mdj_pcm_fill_step(&a->win)) break; } else app_diag(a,-1); int r=run_sim(a,sim_out,sim_script); app_unload(a); app_settings_flush(a); fprintf(stderr,"sim: %d cue write(s), %d error(s)\n",a->cue_saves,a->cue_save_errors); if(a->jog.kind!=MDJ_JOG_NONE) fprintf(stderr,"sim: jog display %d frame(s) written, %d error(s)\n",a->jog.writes,a->jog.errors);
    if(a->pln_open){ fprintf(stderr,"sim: prolink: rx %u tx %u (%u failed), %u unparsed, %u without a kernel time; beats sent %u, late (> 2 ms) %u, dropped %u, latest %u us; superseded unsent %u, held %u\n",a->pln.rx,a->pln.tx,a->pln.tx_fail,a->pl_bad,a->pln.ts_missing,
        MDJ_PLNET_GET(a->pln.beats_sent),MDJ_PLNET_GET(a->pln.beats_late),MDJ_PLNET_GET(a->pln.beats_dropped),MDJ_PLNET_GET(a->pln.late_max_us),a->bt.superseded,a->bt.held); app_beat_diag(a,"sim: "); mdj_plnet_close(&a->pln); }
    if(a->have_lib) mdj_lib_free(&a->lib); if(a->have_rlib) mdj_lib_free(&a->rlib); free(a->br.idx); free(a->deck_snap); if(a->link_open) mdj_link_close(&a->link); free(a); return r; }                 /* (LeakSanitizer: nothing left behind) */

  /* device */
  g_app=a; { struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_handler=on_term; sigaction(SIGTERM,&sa,0); sigaction(SIGINT,&sa,0); }
  signal(SIGPIPE,SIG_IGN); signal(SIGHUP,SIG_IGN);
  { const char*hb=getenv("MDJ_HEARTBEAT"); if(hb&&*hb){ snprintf(a->hb_path,sizeof a->hb_path,"%s",hb); a->hb_last_us=now_us()-2000000; app_heartbeat(a); } }
  { const char*ho=getenv("MDJ_HANDOVER"); struct stat hs;                          /* the hand-over note: a file, never an MTD or memory device (G4) */
    if(ho&&*ho){ if(stat(ho,&hs)==0&&mdj_dev_forbidden(hs.st_mode,hs.st_rdev)) fprintf(stderr,"MDJ_HANDOVER=%s: an MTD or memory device: no hand-over note\n",ho); else snprintf(a->ho_path,sizeof a->ho_path,"%s",ho); } }
  /* the control device, the crash handler and the mute come FIRST, before anything reads the stick (Addendum 58 review F9).
   * A takeover may have killed the stock app with its outputs live, and the stick (export.pdb, MDJ_KEYMAP.txt, the
   * settings, MYSETTING*.DAT) is untrusted input: a crash while the mount parses it mutes, and so does the MDJ_STOCK hand-over
   * at start (app_shutdown mutes before its _exit). /dev/keyb is single-open: this is its one open, and the _exit or the
   * crash releases it for the stock app. The unit type is asked for after the mount (MDJ_KEYMAP.txt first: F6). */
  mdj_out_open(&a->out,keyb,vfd); mdj_out_guard(&a->out,keyb,vfd); a->have_out=a->out.keyb_fd>=0;   /* never an MTD or memory device (G4) */
  if(a->have_out){ app_crash_install(&a->out); mdj_out_ext_mute(&a->out,1); }   /* a crash from here on mutes first (AUD-7, Addendum 58) */
  /* then the console's 600 s blank timer, still before the stick (INIT-6; F29): the tty0 write takes the console semaphore,
   * which a blank that had fired would hold, so it comes before the step that may crash or stall, and a first run that ends
   * in the mount has disarmed the timer all the same. fb0 is opened and mapped first, and only where it opens is tty0
   * written (never on a host without a framebuffer); the open leaves the panel as it is. The pan to fb0 (INIT-5) and the
   * first frame wait for the hand-over check below: an MDJ_STOCK start, or a run that crashes while it reads the stick,
   * leaves the panel and modexample's flip state to the stock app (G1). */
  int fb_open=mdj_fb_open(&a->fb,fbdev)==0;
  if(fb_open&&!a->sim) fprintf(stderr,"console: %s\n",mdj_console_disarm(tty0)==0?"blank timer disarmed, cursor off (as the stock app's init lcd)":"tty0 not written: the 600 s blank stays armed if the stock app never ran");   /* INIT-6, Addendum 58 */
  /* a crashed previous run leaves its mount behind (the kernel keeps it): the stick would then look "present" with no device
   * to watch, and the stock app's own mount would find it busy. Detach it and mount afresh. (Addendum 42) */
  if(path_is_mountpoint(a->stick)==1){ fprintf(stderr,"usb: %s was still mounted (a previous run ended without unmounting): detached\n",a->stick); umount2(a->stick,MNT_DETACH); }
  if(app_mount_stick(a)<0) fprintf(stderr,"no library on %s (yet)\n",a->stick);
  if(a->handover) app_shutdown(a,42,a->handover);                           /* MDJ_STOCK on the stick at start: muted above */
  if(fb_open) app_fb_two(a);                                                 /* the panel driver's two buffers, else the pan to fb0 (INIT-5), once nothing hands it back at the start (G1) */
  a->have_fb=fb_open;
  if(a->have_out){ a->unit_type=mdj_jog_query_unit(a->out.keyb_fd); a->npads=mdj_unit_pads(a->unit_type); mdj_keymap_unit(&a->km,a->unit_type); mdj_led_unit(a->unit_type); a->km_unit=1; mdj_jog_attach(&a->jog,a->out.vfd_fd,a->unit_type); fprintf(stderr,"unit type 0x%x (%s) -> %d hot cue pads, jog display: %s\n",a->unit_type,mdj_unit_name(a->unit_type),a->npads,a->jog.kind==MDJ_JOG_HT1621?"HT1621 rings":a->jog.kind==MDJ_JOG_LEDRING?"36-LED ring":"none"); }
  a->fb_rot_on=1; app_fb_rot(a,1);                                               /* the screen's way round: the unit type is known now (mdj_fb.h) */
  /* ONE descriptor for /dev/keyb (mdj_output.h): the driver refuses a second open with EBUSY, so the input reads use the
   * control device's fd — a separate O_RDONLY open here made every boot on the unit end in exit 43 (reviewer finding B1) */
  int kfd=a->have_out?a->out.keyb_fd:-1;
  if(!a->have_out) fprintf(stderr,"%s: %s%s\n",keyb,strerror(a->out.keyb_errno),a->out.keyb_errno==EBUSY?" (another program has it open: the stock app, or a second player)":"");
  if(a->out.vfd_fd<0) fprintf(stderr,"%s: %s (jog display off)\n",vfd,strerror(a->out.vfd_errno));
  /* audio power-up in the stock app's order (Addendum 38): ext-mute on (the driver boots that way; said explicitly, above,
   * before the stick: F9), the DAC card picked like the stock app picks it, the DAC-error fix right after the open, then the
   * audio thread's settle signal */
  { char dev[64],mir[64],why[160]; mdj_alsa_pick(0,0,dev,sizeof dev,mir,sizeof mir,why,sizeof why); if(!pcm) pcm=strdup(dev); fprintf(stderr,"audio: %s -> %s%s\n",why,pcm,pcm2?" (--pcm)":"");
    snprintf(g_pcm2,sizeof g_pcm2,"%s",pcm2?pcm2:mir); if(!strcmp(g_pcm2,pcm)) g_pcm2[0]=0; }
  if(mdj_alsa_ensure_node(pcm,0)<0) fprintf(stderr,"audio: %s does not exist and sysfs has no numbers for it\n",pcm); if(g_pcm2[0]) mdj_alsa_ensure_node(g_pcm2,0);
  /* the output geometry (Addendum 51): the stick's settings (loaded at the mount above), or this run's --audio */
  if(a->audio_cli){ app_audio_cli(a); fprintf(stderr,"audio: --audio %d:%d:%d for this run (self-tuning off, nothing saved)\n",a->set.audio_period,a->set.audio_periods,a->set.audio_rewind); }
  snprintf(g_pcm,sizeof g_pcm,"%s",pcm); a->au_periods_want=0;
  if(mdj_alsa_open(&g_alsa,pcm,44100,(unsigned)a->set.audio_period,(unsigned)a->set.audio_periods)<0) fprintf(stderr,"audio device unavailable\n");
  else { if(a->have_out) mdj_out_dac_fix(&a->out); int tr=mdj_thread_start(&a->au_th,audio_thread,a);   /* 256 KiB: the mlockall below pins a thread's whole stack (Addendum 54) */
    if(tr){ a->au_thread_err=tr; fprintf(stderr,"audio: the audio thread could not start (%s)\n",strerror(tr)); } else a->have_audio=1; }   /* no audio thread: exit 43 below, like no device */
  /* the LINK port (Addendum 53): beacons for BEAT SYNC, the file service when link_share is on; nothing persistent is touched */
  unlink("/tmp/mdj_link_export.pdb");                                              /* a killed run's copy of the other player's library (RAM) */
  if(mdj_link_open(&a->link,MDJ_LINK_UDP,MDJ_LINK_TCP,"/sys/class/net",0,0)==0){ a->link_open=1;                 /* id 0: the LINK port's MAC gives it (stable across restarts); no beacon before the port is there */
    if(a->set.link_share){ if(mdj_link_serve_start(&a->link,a->stick)==0){ a->link_serving=1; mdj_link_serve_on(&a->link,a->stick_present); } else fprintf(stderr,"link: file service on tcp %d could not start: %s\n",MDJ_LINK_TCP,strerror(errno)); }
    fprintf(stderr,"link: udp %d (beacons), file service %s\n",MDJ_LINK_UDP,a->link_serving?"on":"off"); }
  else fprintf(stderr,"link: no UDP socket (%s): BEAT SYNC off\n",strerror(errno));
  /* keep every page of the player resident: the 64 MB box has no swap, so this costs nothing and spares the audio thread a
   * page fault on a path it has not run yet (Addendum 51). Best effort: a refusal is logged, not fatal. Assumes root (the
   * checker runs us as root, no RLIMIT_MEMLOCK); under a memlock limit MCL_FUTURE would make the later 10 MB window mmap fail. */
  if(mlockall(MCL_CURRENT|MCL_FUTURE)!=0) fprintf(stderr,"mlockall: %s (going on without)\n",strerror(errno));
  app_diag(a,kfd);                                                               /* MDJ_DIAG on the stick: write MDJ/diag/<n>/ first (Addendum 35) */
  /* a player that cannot show, hear or read the hardware must not sit there looking alive (Addendum 42): exit 43 sends the
   * checker straight to the next candidate — the stock app, for the baked player — instead of a dark unit. After MDJ_DIAG,
   * whose report is exactly what a first boot with a missing device needs. */
  if(!a->have_fb||kfd<0||!a->have_out||!a->have_audio){ char why[512],kb[320]="";
    if(!a->have_out) snprintf(kb,sizeof kb," no control/input device (%s: %s)",keyb,strerror(a->out.keyb_errno));
    snprintf(why,sizeof why,"cannot drive this hardware:%s%s%s",a->have_fb?"":" no framebuffer",kb,a->have_audio?"":a->au_thread_err?" no audio thread":" no audio device");
    app_shutdown(a,43,why); }
  if(t_mp3) app_load_files(a,t_mp3,t_dat,t_ext,0);
  /* the 1 ms reader (FINDINGS Addendum 78 §1, mdj_reader.h): from here on the one thread that reads /dev/keyb and writes its LED records,
   * the main loop acting on what it posts. Started after MDJ_DIAG, which reads the device itself. With MDJ_NOREADER_FLAG there as the player
   * starts (DECISIONS Q147: the screen's frames with and without the reader, compared in a session) it is not started, and the main loop
   * reads once a pass through the same step, test player 5.1's way, as when the thread cannot start (app_input_pass) */
  { pthread_mutex_lock(&a->mx); app_rd_settings(a); pthread_mutex_unlock(&a->mx);
    int off=app_noreader(MDJ_NOREADER_FLAG), tr=off?0:mdj_thread_start(&a->rd_th,app_reader,a); a->rd_thread=!off&&tr==0;
    if(!off&&tr) fprintf(stderr,"input: the 1 ms reader could not start (%s): the main loop reads /dev/keyb once a pass, as before\n",strerror(tr));
    else if(!off) fprintf(stderr,"input: the 1 ms reader reads /dev/keyb every %d us while the jog is touched or turning (a count or a touch within %d ms), every %d us otherwise (DECISIONS Q160; SCHED_FIFO %d asked), the jog fed every %d us and at each touch change, the nudge every read\n",MDJ_RD_PERIOD_US,MDJ_RD_ACTIVE_US/1000,MDJ_RD_SLOW_US,MDJ_RD_PRIO,MDJ_RD_FEED_US); }
  int64_t last=now_us(), last_ui=0, last_stick=0; int frame=0; a->fb_log_us=last;
  while(a->run){
    int64_t t=now_us();
    app_input_pass(a,kfd,t,&last);                                                 /* /dev/keyb read here when the reader is off; then what was read: the keys, the BROWSE
                                                                                    * knob, the fader, the hatch (mdj_reader.h) */
    if(t-a->jr_poll_us>=100000){ a->jr_poll_us=t; app_jogrec_poll(a,access(MDJ_JR_FLAG,F_OK)==0,MDJ_JR_OUT); app_knob_poll(a,MDJ_KNOBCAL_FILE);   /* the jog
                                                                                    * recorder's flag file (mdj_jogrec.h); the knob's calibration (test player 6c) */
      app_framerec_poll(a,access(MDJ_FR_FLAG,F_OK)==0,MDJ_FR_OUT); app_urgency_poll(a,MDJ_URGENCY_FILE); }   /* the per-frame record's flag (mdj_framerec.h);
                                                                                    * the urgency rule's switch (test player 6f, DECISIONS Q200, Q203) */
    if(t-last_stick>1000000){ last_stick=t;
      if(a->stick_present&&!app_stick_probe(a)) app_stick_gone(a);
      else if(a->stick_present&&a->stick_dev[0]&&path_is_mountpoint(a->stick)==0) app_stick_remount(a);   /* long-EJECT's umount -l (Addendum 42) */
      else if(!a->have_lib) app_mount_stick(a);
      app_log_cap(); }
    app_heartbeat(a);
    if(!a->stick_present&&!a->track_remote&&a->deck&&a->win.underruns>a->under_at_gone){ pthread_mutex_lock(&a->mx); if(a->deck->clk.playing){ a->deck->clk.playing=0; if(!a->deck->slip_paused){ a->deck->ramp_dir=0; a->deck->ramp_q16=65536; } app_toast(a,"USB REMOVED: PAUSED"); } pthread_mutex_unlock(&a->mx); }
    app_track_ended(a);
    app_sync_step(a,t);                                                           /* BEAT SYNC / MASTER and the LINK port (Addendum 53) */
    app_link_poll(a);                                                             /* the LINK library job's result, when it is done */
    if(a->have_fb&&mdj_fb_due(&a->fb,t,last_ui)){ last_ui=t; app_draw(a,&a->fb); mdj_fb_flip(&a->fb); if((frame++&3)==0) app_leds(a); }   /* a frame every 40 ms at most, every
                                                                                    * 33.3 ms with the panel's refresh taken, at the start or on a retry (two buffers: not before a
                                                                                    * refresh has passed since the last flip, 40 ms or it + 2 ms; mdj_fb.h, DECISIONS Q130, Q202) */
    if(a->have_fb&&last_ui==t) app_fb_retry(a,t);                                 /* the refresh measured again, a pass right after this frame's flip, while no track plays,
                                                                                    * in the first 5 minutes (test player 6e, DECISIONS Q202, Q205: at most two refreshes, 1 ms and
                                                                                    * a wake-up a pass, about 38.5 ms with the unit quiet and 47 ms busy at 18.68 ms) */
    if(a->have_fb&&last_ui==t&&a->fr.on) app_fr_end(a,&a->fb);                    /* the frame's record, after its flip (test player 6f, mdj_framerec.h) */
    if(a->have_fb&&t-a->fb_log_us>60000000){ a->fb_log_us=t; app_fb_log(a,0); }   /* the screen, once a minute (mdj_fb.h): the copy's cost, or the two buffers' flips a
                                                                                    * minute, their frame times and where the refresh stands */
    if(t-a->min_log_us>60000000){ a->min_log_us=t; app_minute_log(a); app_mirror_log(a); }   /* the decoder's urgent stretches, the knob's dropped counts; the
                                                                                    * mirror's counters (test player 6c) */
    if(t-a->last_jog_us>40000){ a->last_jog_us=t; app_jog(a,t); }
    if(a->set.dirty&&t-a->set.dirty_since_us>2000000) app_settings_flush(a);
    if((frame&15)==0) app_cue_tick(a,t);
    app_audio_step(a,t);                                                          /* self-tuning (Addendum 51) */
    app_au_take(); app_au_rt_say(); app_rd_say();                                 /* the audio thread's lines (mdj_aulog.h): it never prints itself; its
                                                                                    * SCHED_FIFO refused, said once (release A60's review, its L2); the reader's unprinted */
    if(a->dec_run) mdj_decprio_kick(&a->dprio,a->win.seek_req,a->win.want,a->win.base,a->win.len,a->win.total);   /* a re-centre asked for: the decoder's level
                                                                                    * raised at once, not after its step (test player 6f's check, M1) */
    usleep(2000);
  }
  if(a->handover) app_shutdown(a,42,a->handover);
  app_shutdown(a,a->term?0:a->exit_code,a->term?"SIGTERM/SIGINT: clean stop":"main loop ended");
  return 0;
}

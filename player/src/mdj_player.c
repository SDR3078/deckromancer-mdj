/* mdj_player.c — the player for the Gemini MDJ (i.MX23): the whole program begins here, with its state, its start, its
 * main loop and its end.
 *
 * The DJ picks a track in the library that rekordbox has put on the stick. A decoder fills a window of sound around the
 * playhead (dj/mdj_pcm.h). The deck renders from it what is to be heard (dj/mdj_deck.h), and the audio thread writes
 * that to the sound card. The beat grid, the waveforms and the cue points come from rekordbox's analysis files. The
 * buttons, the jog and the knobs are records of /dev/keyb, and the lights go out there as well.
 *
 * ONE PROGRAM, ONE COMPILE. This file includes all the rest. Beside it only libmad (mp3/) and atomics_mt.c are
 * compiled. A file uses what is included above it, so their order counts.
 *   common/mdj_*.h   what a program without a deck could use as well
 *   dj/mdj_*.h       the deck, the tracks, the library, the sync, LINK. Each stands for itself, and the tests include
 *                    it alone. But mdj_deck_*.h, mdj_library_*.h and mdj_src_*.h are pieces of mdj_deck.h,
 *                    mdj_library.h and mdj_src.h, which alone include them
 *   dj/app_*.h       what this program makes of them, with the state (app_t) and the deck lock that stand below. This
 *                    file includes these of them, each where its turn comes:
 *       app_load.h    what is written to the stick; a track read, let go, and followed by the next one
 *       app_sync.h    what the keys do to the deck; BEAT SYNC and MASTER; Pro DJ Link and the LINK port
 *       app_audio.h   the audio thread
 *       app_screen.h  the screens, the jog's display and the lights; the diagnostics and the per-frame record
 *       app_link.h    the other player's stick, the two sources, the browser
 *       app_input.h   the buttons, the jog and the knobs, on the 1 ms reader and in the main loop
 *       app_stick.h   the stick: found, gone, mounted again; its keymap, settings and library taken
 *       app_sim.h     the simulator, which the unit never runs
 * Three of these, app_load.h, app_sync.h and app_screen.h, are lists of pieces: other app_*.h, which nobody else
 * includes. The list says what each piece is about, and a new piece goes in there.
 *
 * THE THREADS, by their weight. How each one is stopped: common/mdj_thread.h.
 *   audio_thread           in real time, 50. It renders a period under the deck lock, and then writes it to the card
 *                          (app_audio.h)
 *   mdj_plnet_beat_thread  in real time, 45. It sends our beats to the network at their time (dj/mdj_plnet.h)
 *   app_reader             in real time, 40: the 1 ms reader. It reads /dev/keyb, acts at once on what touches only the
 *                          deck, and hands the rest to the main loop (app_input.h, dj/mdj_reader.h)
 *   the main loop          an ordinary thread. It does all that no other does: the keys, the screen, the network, the
 *                          stick
 *   mdj_link_server        an ordinary thread. It gives the other player our stick to read (dj/mdj_link.h)
 *   app_ld_thread          an ordinary thread, for as long as a track loads (dj/app_loadjob.h)
 *   app_link_job           an ordinary thread, for as long as the other player's library comes (app_link.h)
 *   app_save_job           nice 10, for as long as something is written to the stick (dj/app_save.h)
 *   dec_thread             nice 10, and -5 while it must hurry. It fills the window (below; dj/mdj_decprio.h)
 *
 * THE DECK LOCK, dk.mx, is the only lock of our own. Under it stand the deck and what app_t names. The audio thread
 * takes it every period, the main loop for moments, and the 1 ms reader only tries it. The audio thread has to wait for
 * whoever holds it. So the lock inherits priority, and nobody allocates, prints or waits while he holds it: a line for
 * the log goes out after it (app_fprintf), and what is to be freed is freed after it. All else that the threads share
 * is single words with one writer each, or a ring that needs no lock. app_t says of each part who writes it and who
 * reads it. The compiler looks after the lock (common/mdj_marks.h), and tests/lockalloc_test.c after what is done under
 * it.
 *
 * ONE PASS OF THE MAIN LOOP, app_unit_pass. It rests for 2 ms after each.
 *   1. What the 1 ms reader has handed over: a load that has ended, the keys, the BROWSE knob, the fader, the knobs
 *      (app_input_pass).
 *   2. Every 100 ms the flag files in /tmp, which start and stop the two recorders.
 *   3. Every second the stick: is it out, has it been unmounted, is there one at last? And the log's size.
 *   4. The heartbeat. And the deck is paused where the stick is out and its decoded sound has run out.
 *   5. The track's end (app_track_ended), the network and the sync (app_sync_step), the LINK job's result
 *      (app_link_poll).
 *   6. A frame if one is due, with every fourth the lights. The jog's display every 40 ms. The log's lines of each
 *      minute.
 *   7. What the stick is to get: the settings 2 s after a change, the cue points 1.5 s after the last one. A job
 *      writes them (app_save_job), and what became of the last one is taken over first (app_save_poll).
 *   8. What the audio thread asks for and says, and whether the decoder has to hurry.
 *
 * THE CONTRACT WITH mdj_checker.sh. The player must always be able to give the unit back. FINDINGS Addendum 42
 *   exit 42             to the stock app and its updater, for this boot. SHIFT and EJECT were held for 3 s and let go
 *                       (common/mdj_hatch.h), or a stick has a file or folder whose name begins with MDJ_STOCK, on any
 *                       partition (common/mdj_stick.h). Neither needs the button map, the screen or the sound
 *   exit 43             this unit cannot be driven: no framebuffer, no /dev/keyb or no sound. The checker goes on to
 *                       the next candidate, and does not start the player over and over
 *   exit 0              a clean stop, by SIGTERM or SIGINT: the cue points and settings are written, the stick is
 *                       unmounted
 *   MDJ_HANDOVER=FILE   the reason for a hand-over is written there first. The checker trusts it more than the exit
 *                       code, so the stock app comes even if the rest of the shutdown crashes
 *   MDJ_HEARTBEAT=FILE  the checker takes this file away every 15 s, and the main loop makes it again within a second.
 *                       The checker ends a player that has not done so for a minute. One that never made the file is
 *                       not watched (SAFETY B3), so the start makes it before it touches a device or the stick
 *   --ping              prints "mdj_player ping ok" and ends, before anything is touched: how the checker tries a
 *                       player from the stick
 *
 * THE CALL on the unit; that of the simulator stands in app_sim.h:
 *   mdj_player [--stick /tmp/0] [--keyb /dev/keyb] [--vfd /dev/vfd] [--fb /dev/fb0] [--tty0 /dev/tty0]
 *   --pcm DEVICE     the sound card. Without it /proc/asound/cards says which it is (common/mdj_audio.h)
 *   --pcm2 DEVICE    the card that mirrors it; none: no mirror
 *   --audio PERIOD:PERIODS[:REWIND]  the sound's buffer for this run, instead of the stick's settings. It does not tune
 *                                    itself then
 *   --settings FILE  the settings are read and written there, not on the stick
 *   --gapless        an MP3 without the silence that its encoder has put before and after it
 *
 * Nothing on the way of the sound uses floating point: the processor has none, and each step of it would be a call.
 * libmad runs with FPM_ARM. */
#define _GNU_SOURCE 1 /* fopencookie for the LINK file client (mdj_link.h); syscall (mdj_plnet.h) */
#define MDJ_PCM_DEBUG
/* (a device that mdj_devguard.h refuses: its line goes through app_au_say, app_audio.h, for the audio thread may open
 * one, and it does not print) */
static void app_au_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define MDJ_DEVGUARD_SAY(...) app_au_say(__VA_ARGS__)
/* the per-frame record (mdj_framerec.h). While it runs (g_fr_on, the main loop's word) the reads of the stick are
 * timed, into g_src_io_us, which belongs to the thread that decodes; and so are two points inside the deck's screen
 * (mdj_ui.h). While it does not run, each of these costs the load of one word */
#include <stdint.h>
static volatile int g_fr_on;
static uint32_t g_src_io_us;
static int64_t g_ui_mark[2];
#include "common/mdj_marks.h" /* who holds the deck lock, what the audio thread may do: checked by the compiler */
#include "common/mdj_now.h"   /* mdj_now_us: the one clock */
#define MDJ_SRC_IO(stmt)                                 \
  do {                                                   \
    int64_t t_io = MDJ_LOAD(g_fr_on) ? mdj_now_us() : 0; \
    stmt;                                                \
    if (t_io)                                            \
      g_src_io_us += (uint32_t)(mdj_now_us() - t_io);    \
  } while (0)
#define MDJ_UI_MARK(k)               \
  do {                               \
    if (MDJ_LOAD(g_fr_on))           \
      g_ui_mark[(k)] = mdj_now_us(); \
  } while (0)
#include "common/mdj_parts.h"
#include "dj/mdj_pcm.h"
#include "dj/mdj_deck.h"
#include "dj/mdj_anlz.h"
#include "dj/mdj_wave.h"
#include "dj/mdj_cues.h"
#include "dj/mdj_anlz_write.h"
#include "dj/mdj_library.h"
#include "dj/mdj_ui.h"
#include "common/mdj_keymap.h"
#include "common/mdj_input.h"
#include "common/mdj_lights.h"
#include "common/mdj_jogring.h"
#include "dj/mdj_settings.h"
#include "dj/mdj_mysetting.h"
#include "dj/mdj_diag.h"
#include "dj/mdj_keyname.h"
#include "common/mdj_hatch.h"
#include "common/mdj_stick.h"
#include "dj/mdj_sync.h"
#include "dj/mdj_syncsum.h"
#include "dj/mdj_link.h"
#include "dj/mdj_plnet.h"
#include "common/mdj_outclock.h"
#include "common/mdj_tclk.h"
#include "common/mdj_thread.h"
#include "common/mdj_job.h"
#include "dj/mdj_decprio.h"
#include "common/mdj_rotary.h"
#include "dj/mdj_reader.h"
#include "dj/mdj_jogrec.h"
#include "dj/mdj_framerec.h"
#include "dj/mdj_knob.h"
#include "common/mdj_aulog.h"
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
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/syscall.h>
#include <sched.h>
#include <signal.h>
#include <dirent.h>
#include <strings.h>
#include <errno.h>
#include <stdarg.h>

/* ---- the lines that are said while the deck lock is held ----
 * stdio has a lock of its own, which knows no priorities. A print under the deck lock could wait there for another
 * thread in the middle of its print, and the audio thread, which needs the deck lock every period, would wait along. So
 * from here on, in this file and in the app_*.h, every fprintf is app_fprintf. A line to stderr whose thread holds the
 * deck lock goes into a buffer (vsnprintf: no lock, no allocation, no system call), and out in its turn once the lock
 * is let go. For this every lock, trylock and unlock from here on is one of the three below, which note who holds the
 * deck lock.
 *
 * Two threads never print. The audio thread has lines of its own (app_au_say). The 1 ms reader tries the lock by itself
 * (mdj_reader.h, above), and what it would say is only counted, and the main loop says how much that was (app_rd_say).
 * DECISIONS Q199 */
static char g_ml_buf[8192];
static uint32_t g_ml_n, g_ml_lost;
static int g_ml_held;
static pthread_t g_ml_owner;
/* the 1 ms reader, which makes itself known here (app_reader), and its lines that were not printed. It alone writes
 * these */
static pthread_t g_rdt;
static int g_rdt_set;
static uint32_t g_rdt_unsaid;

MDJ_LOCKS_DECK
static int app_mx_lock(pthread_mutex_t *m) {
  int r = pthread_mutex_lock(m);
  if (!r && !g_ml_held++)
    MDJ_STORE(g_ml_owner, pthread_self());
  return r;
}

MDJ_TRIES_DECK
static int app_mx_trylock(pthread_mutex_t *m) {
  int r = pthread_mutex_trylock(m);
  if (!r && !g_ml_held++)
    MDJ_STORE(g_ml_owner, pthread_self());
  return r;
}

/* (the holder's lines: copied while it still holds the lock, so the next holder's cannot overwrite them, and written
 * once it is let go) */
__attribute__((noinline)) static int app_mx_unlock_say(pthread_mutex_t *m) {
  char b[sizeof g_ml_buf];
  uint32_t n = g_ml_n, lost = g_ml_lost;
  memcpy(b, g_ml_buf, n);
  g_ml_n = 0;
  g_ml_lost = 0;
  g_ml_held = 0;
  MDJ_STORE(g_ml_owner, (pthread_t)0);
  int r = pthread_mutex_unlock(m);
  if (n)
    fwrite(b, 1, n, stderr);
  if (lost)
    fprintf(stderr, "log: %u line(s) said under the deck lock dropped (its buffer full)\n", lost);
  return r;
}

MDJ_UNLOCKS_DECK
static int app_mx_unlock(pthread_mutex_t *m) {
  if (g_ml_held == 1 && (g_ml_n || g_ml_lost))
    return app_mx_unlock_say(m);
  if (!--g_ml_held)
    MDJ_STORE(g_ml_owner, (pthread_t)0);
  return pthread_mutex_unlock(m);
}

__attribute__((format(printf, 2, 3))) static int app_fprintf(FILE *f, const char *fmt, ...) {
  /* (the 1 ms reader's thread: not printed, counted) */
  if (__atomic_load_n(&g_rdt_set, __ATOMIC_ACQUIRE) && pthread_equal(pthread_self(), g_rdt)) {
    MDJ_STORE(g_rdt_unsaid, MDJ_LOAD(g_rdt_unsaid) + 1);
    return 0;
  }
  va_list ap;
  va_start(ap, fmt);
  int r;
  if (f == stderr && pthread_equal(MDJ_LOAD(g_ml_owner), pthread_self())) {
    uint32_t room = (uint32_t)sizeof g_ml_buf - g_ml_n;
    r = vsnprintf(g_ml_buf + g_ml_n, room, fmt, ap);
    if (r >= 0 && (uint32_t)r < room)
      g_ml_n += (uint32_t)r;
    else {
      g_ml_buf[g_ml_n] = 0;
      g_ml_lost++;
    }
  } else
    r = vfprintf(f, fmt, ap);
  va_end(ap);
  return r;
}

#undef pthread_mutex_lock
#undef pthread_mutex_trylock
#undef pthread_mutex_unlock
#undef fprintf
#define pthread_mutex_lock(m)    app_mx_lock(m)
#define pthread_mutex_trylock(m) app_mx_trylock(m)
#define pthread_mutex_unlock(m)  app_mx_unlock(m)
#define fprintf(...)             app_fprintf(__VA_ARGS__)

#define PERIOD   512
/* (PERIOD is the simulator's block. The unit's is audio_period, of the settings) */
/* the window around the playhead, s: all of it, and what is kept behind the playhead (mdj_pcm.h) */
#define WINDOW_S 60
#define BEHIND_S 20

enum { SCREEN_DECK = 0, SCREEN_BROWSE = 1 };

static const int PITCH_RANGES[] = {6, 10, 16, 100};
/* My Settings BEAT JUMP index (1/2 beat is not supported: 1) */
static const int BEATJUMP_BEATS[8] = {1, 1, 2, 4, 8, 16, 32, 64};

/* what starts our deck (app_sync_start). A key, which is PLAY, a hot cue or SEARCH let go: it waits for the beat, half
 * a beat at most, or starts so much further on. A track by itself, the next one or after TRACK SEARCH: it waits a beat
 * at most, for its first sound is never cut. RELOOP: it never waits, but starts so much further on in the loop.
 * FINDINGS Addendum 107 §2 */
typedef enum { APP_START_KEY = 0, APP_START_TRACK, APP_START_LOOP } app_start_t;

/* a walk along the list that a track came from, TRACK SEARCH's or CONTINUE's (app_walk.h). It goes with the load that
 * it asks for (app_ld_t.walk), and comes back where that track does not play. The main loop's */
typedef struct {
  int dir; /* 1 forward, -1 back; 0: no walk (a load that was picked has none) */
  /* play: the track that it finds is to play (for TRACK SEARCH that is asked again as the old track goes). show: it is
   * TRACK SEARCH's, for which LOAD LOCK counts, as it does not for CONTINUE */
  int play, show;
  int remote, mode;  /* whose library; its list: 0 all the tracks, 2 the playlist `list` */
  uint32_t list, id; /* the track it stands at */
  /* that track's place in the playlist, once it was looked up */
  uint32_t entry;
  int placed;
  int passed, unread; /* the tracks passed over so far, and how many of them could not be read */
  int emptied, was; /* one of its loads took the old track off the deck, and what the deck was before (app_ld_t.was) */
} app_walk_t;

/* a load (app_loader.h, app_loadjob.h). The main loop fills in what it asks for before the job starts: the files, what
 * the screen says of the track, whose stick it is on, the list it came from, and the settings, the jog, the pitch and
 * KEY SYNC as they are then. The job gives back the rest from `r` on: the grid, the waveforms, the cue points and the
 * deck */
typedef struct {
  char mp3[PATH_MAX], dat[512], ext[512], art[256], root[256], key[16];
  int has_dat, has_ext, has_meta, remote, sets, ts_mode, play, was, key_sync;
  uint32_t ip, id, ts_pl;
  mdj_ui_meta_t meta;
  mdj_settings_t set;
  int trim;
  uint32_t ticks;
  int32_t pitch;
  int r;
  int64_t open_us;
  uint32_t rate, total;
  int big;
  mdj_grid_t grid;
  mdj_wave_t wave;
  mdj_cues_t cues;
  mdj_anlz_file_t anlz[2];
  int lossy, damaged, heals;
  mdj_deck_t *dk;
  /* chained: it follows a load that it has stopped, and takes over what that one had found on the deck (was). check:
   * its sample rate is read first, 1 under way, 2 read; 3: it waits for a save's place (app_save_full), the old track
   * still there. why: what the job failed of, or that read (LD_WHY_*). lock: LOAD LOCK as the track was picked. sr,
   * sr_err: that rate, and why it is 0 (mdj_src_rate_of's errno). ip_was: the player that the LINK client read from
   * before. t0: when the load began */
  int chained, check, why, lock;
  uint32_t sr, ip_was;
  int sr_err;
  int64_t t0;
  app_walk_t walk; /* the walk that asked for it */
  /* the memory (app_loadjob.h): what the player held beside a track as the load began, what the libraries that are not
   * there yet would take, and what the source takes, which is the job's to say */
  uint64_t ram_rest, ram_later, ram_src;
  /* (big, above: an analysis file is longer than the player takes, bit 0 the .DAT, bit 1 the .EXT) */
  /* the save that still writes this track's own cue points (app_save_t.no): they are read behind it. 0: none */
  uint32_t after;
} app_ld_t;

/* a save, as the main loop hands it to the job (app_save.h): a copy of what is to be written, so that the job needs
 * nothing of the player that can change meanwhile. From r on the job says what became of it */
enum { APP_SAVE_CUES = 1, APP_SAVE_SETTINGS, APP_SAVE_RO };

typedef struct {
  int what;    /* a track's cue points; the settings; or nothing, the stick is only to be read-only again. 0: none */
  uint32_t no; /* its number, counted up */
  /* the cue points, with what rekordbox had stored with them, and the track's two files, whose fingerprints the job
   * brings up to date. gen: the deck's cue_gen that they are; load: which load that deck is of. heals: nothing but old
   * lists is to be put right, and with let_be the .DAT's alone. last: the track leaves the deck, and there will be no
   * other try */
  mdj_cues_t cues;
  mdj_anlz_file_t anlz[2];
  uint32_t gen, load;
  int heals, let_be, last;
  mdj_settings_t set; /* the settings, and whether they go into a file of --settings' (else onto the stick) */
  int own_file;
  /* of each file, as it was opened and as it was written (mdj_anlz_write.h; of the settings res[0], app_save_settings);
   * and the errno. rwe: why the stick could not be made writable. ro: why not read-only again; 0: it is; -1: it was not
   * touched */
  int r[2], res[2], err, rwe, ro;
} app_save_t;

/* the beat that was posted last (net.bt: app_beatpost.h, app_pl_next_beat). Which one: gen the load, idx the beat in
 * the grid (INT64_MIN: the deck has jumped since), pframe its frame; frame, pos and jump_gen are the last look's, the
 * beat found by it, where the deck was, and the jump it knew. When it is due: due_us (0 once it has gone), last_due,
 * and by how much it may move and still be the same (pnw). What became of the posts: posted, superseded, held, and
 * posted_fb, timed without the output clock (fb: this one). held_this: what was said of it; hseg: in which stretch the
 * beat after it was found. pass_us, post_us: the last pass, the last post. sidx, sdone: the simulator's mailbox */
typedef struct {
  uint32_t gen, jump_gen, pos, frame, pframe, sdone;
  int64_t idx, due_us, last_due, sidx, pnw;
  uint32_t posted, superseded, held, posted_fb;
  int held_this, hseg, fb;
  int64_t pass_us, post_us;
} app_posted_t;

/* The player's state, in parts. A part is what one owner writes. Its note says who writes it, who reads it, and under
 * which lock or through which words:
 *   the main loop   is the main thread: main's loop on the unit, run_sim in the simulator. What it alone writes it
 *                   reads without a lock;
 *   the deck lock   is mx, in dk. The audio thread takes it every period, the 1 ms reader only tries it (SAFETY D5);
 *   the pair        is mdj_thread.h's MDJ_LOAD and MDJ_STORE: an aligned word with one writer, shared without a lock.
 * The small parts come first, for the ARM926 reaches the first 4 KB of a struct in one instruction, and those with the
 * big arrays last. What a thread touches every period or step stands at the front of its part, for a cache line is 32
 * bytes. Each part begins on an 8-byte boundary. DECISIONS Q293 */
typedef struct {
  /* dk: the deck, and what a key does to it, all written under the deck lock. The main loop writes deck, its
   * generations, the pitch and key_sync. The main loop and the 1 ms reader both write the stamp (ev_*), al_* and roll*,
   * each for the keys that it acts on (act_deck_key, app_key_stamp). The reader writes hot_bank (app_rd_step). The
   * audio thread reads deck, oc_gen and the stamp every period, and the reader reads here too */
  _Alignas(8) struct {
    pthread_mutex_t mx;
    mdj_deck_t *deck MDJ_UNDER_DECK_LOCK;
    /* the deck's generation for the output clock (oc): bumped under the lock whenever a->dk.deck is set or cleared */
    uint32_t oc_gen;
    /* the latency probe: the stamp of a transport key. The audio thread says when the first period that was rendered
     * after it reaches the DAC (app_au_key_heard) */
    /* ev_gap_us: how long before the key's read the last one was. The press lies in between */
    uint32_t ev_seq;
    int ev_key;
    int64_t ev_t_us, ev_gap_us;
    uint32_t load_gen;            /* counts the loads. For a --track file it is the track's id in our beacon */
    int32_t pitch_q16, fader_q16; /* fader_q16: what the fader says. The deck's own pitch can be the sync's */
    int key_sync;                 /* KEY SYNC is on (app_key_sync_update) */
    /* the hot cue bank: the four HOT CUE buttons are A to D (0) or E to H (1). A tap of SHIFT alone changes it */
    int hot_bank;
    /* AUTO LOOP: the button pressed last. Its loop is the one that begins at the deck's auto_in, and that button again
     * ends it */
    int al_key;
    /* LOOP ROLL held: 1, 2 when it turned slip on itself; the load it began on */
    int roll;
    uint32_t roll_gen;
  } dk;

  /* au: the audio thread's words, and the output's. Each has one writer, and goes through the pair, but for oc_on, a
   * volatile word (SAFETY D5).
   *   The main loop writes, the audio thread reads: run, au_periods_want, which the audio thread clears once it is
   *   refused, and oc_on;
   *   the audio thread writes, the main loop reads: au_xrun_seq, au_periods_now, au_lost, au_lat_frames, and oc, by a
   *   sequence word of its own;
   *   the rest is the main loop's alone. */
  _Alignas(8) struct {
    /* the stop word of the main loop and of the audio thread; 0: stop. A signal handler writes it too (on_term) */
    int run;
    /* the PCM is to be opened anew with so many periods; 0: nothing is asked */
    volatile int au_periods_want;
    /* somebody reads the output clock: SYNC is on, or Pro DJ Link has heard another device. Only then the audio thread
     * asks the driver for its delay after every period, and else only to time a key */
    volatile int oc_on;
    /* the underruns that came while the outputs were live */
    volatile uint32_t au_xrun_seq;
    volatile int au_periods_now; /* the periods that the PCM really runs with, for the driver may round them */
    /* 1 while the output gives no sound and is opened again and again (app_au_failed) */
    volatile int au_lost;
    /* the output frames between a render and the DAC on average, (periods + 1/2) x period, for the time in which the
     * output clock has nothing to say */
    volatile uint32_t au_lat_frames;
    int lost_shown;    /* the screen has said that the output is lost (app_au_lost_show) */
    int have_audio;    /* the sound card is open, and the audio thread runs */
    int au_thread_err; /* it is open, but the audio thread did not start: its errno */
    pthread_t au_th;
    /* the underruns already acted on, and when the buffer was last made longer (app_audio_step); the mirror's counters
     * at their last line in the log (app_mirror_log) */
    uint32_t au_xrun_seen;
    int64_t au_step_us;
    uint32_t mir_logged[4];
    /* --audio: it holds for the whole run, whatever a stick's settings say (app_audio_cli) */
    int audio_cli, cli_period, cli_periods, cli_rewind;
    /* where the DAC is (mdj_outclock.h): the audio thread records and publishes, the main loop reads */
    mdj_oc_t oc;
  } au;

  /* simu: the simulator, and the call's options for it. The main thread's. sim and those options are set at the start,
   * before there is any other thread, and all may read them */
  _Alignas(8) struct {
    int sim;
    /* --net: on a real network, at the pace of the real clock */
    int sim_net;
    int64_t sim_now_us; /* its clock: the time of the sound rendered so far (app_now) */
    /* POSTLATE and SLOWPASS */
    int64_t sim_postlate, sim_slow;
    /* (sim_fb: what SHOT and LOADING are drawn into) */
    const char *shots;
    mdj_fb_t *sim_fb;
    int sim_link;       /* --link-peer: the other player is on the loopback */
    int sim_mlock;      /* --mlock */
    int sim_save_cues;  /* --save-cues */
    int sim_usb_absent; /* USB 0: the stick is out */
    int sim_blink;      /* LEDS: in which half of a blink the lights are read */
    /* FRAMEREC and JOGREC, which stand in for the recorders' flag files */
    int sim_framerec, sim_jogrec;
    /* MDJ_SIM_DRAIN=block: the reader's mailbox is emptied once a block, as by a slow main loop, and not after each
     * record */
    int sim_drain_block;
    /* PITCH: the fader's level; KNOB: the knobs' bytes. Every record has them in it, as on the unit (app_sim_read) */
    int32_t sim_fader;
    uint8_t sim_knob[3];
    /* for the last line: what the silent stop held (mdj_engine.h), and the underruns of every window (app_unload adds a
     * window's), all of them and those while the stick was out */
    uint32_t sim_stops, sim_stops_off;
    int under_total, under_offline;

    /* JOGFILE: a trace of the jog, played read by read (app_sim_jogfile). Its reads: the time from its start, us, the
     * counts summed, the touch line, PLAY. The next one; when it began, and until when the frame heard is logged */
    struct {
      int n, i;

      struct mdj_jf_rd {
        int64_t t;
        int32_t c;
        uint8_t tl, pl;
      } *r;

      int64_t t0, end;
    } sim_jf;

    /* PUSH: the jog turned evenly, read by read (app_sim_push) */
    struct {
      int on, ms, touched;
      int32_t dps;
      int64_t t0, next, end, done, h0, r0, n0;
    } sim_push;

    /* the other player (app_simcdj.h). jit_us: its beats come up to so much late (PEERJITTER), and jit_log: the log
     * says of each by how much (tests/syncsum_check.py) */
    struct {
      int alive, playing, master, sync, grid;
      uint8_t num, mh;
      uint32_t bpm100, sync_n;
      int64_t origin_us, status_us, mh_us, beat_k;
      int8_t key, key_shift;
      int32_t jit_us;
      uint32_t jit_seed;
      int jit_log;
    } sp;
  } simu;

  /* cfg: the settings, as the stick holds them and as they stand. The main loop's. The audio thread reads the sound's
   * (its buffer, the rewind at a jump) as they stand. The 1 ms reader and the load's job have copies of their own
   * (rd's, ld's), and no other thread reads these */
  _Alignas(8) struct {
    mdj_settings_t set;
    int zoom_i, elapsed, range_i, trim_mode;
    int settings_from_arg; /* --settings given (else MDJ/mdj_settings.txt on the stick) */
    /* rekordbox's My Settings, from the stick's PIONEER folder (mdj_mysetting.h) */
    mdj_myset_t myset;
  } cfg;

  /* usb: the own stick, and where it is mounted. The main loop's alone */
  _Alignas(8) struct {
    int under_at_gone; /* the window's underruns when the stick went: one more, and the deck is paused */
    int stick_present, stick_fs;
    int stick_write;   /* it may be written: no MDJ_READONLY on it, and not locked by the kernel (app_stick_rw) */
    int hatch_checked; /* it has been looked through for MDJ_STOCK, once for each stick */
    int km_read;       /* its MDJ_KEYMAP.txt has been read, with or without a library on it */
    /* the export.pdb in which no track could be read: it is not looked at again until it changes (app_lib_unread) */
    int64_t bad_pdb_size, bad_pdb_mtime, bad_pdb_ino;
    int bad_pdb; /* 1: because it is damaged */
    char stick[256];
    char stick_dev[96];
  } usb;

  /* ui: the screen, the jog's display and the LEDs. The main loop's, but for out, the control device. What its LEDs are
   * to be (want, dirty) is written under the deck lock, by the main loop (app_led_state) and by the 1 ms reader, which
   * takes it and writes the record without the lock. The audio thread sends its mutes on out's descriptor. have_out is
   * set before the threads start */
  _Alignas(8) struct {
    int screen;
    int have_fb, have_out;
    uint32_t toast_until_ms;
    char toast[48], toast_next[48]; /* the message, and the one that waits behind it (app_toast) */
    int64_t t0_us;                  /* when the player started: the screen's clock counts from it (app_ui_ms) */
    /* the copy of the deck that the screen is drawn from (app_deck_snap) */
    mdj_deck_t *deck_snap;
    int vinyl_lit;
    int lamp_fast; /* one of the LEDs blinks fast (app_led_state): they are seen to in every frame */
    int64_t last_jog_us;
    /* the jog's center display (mdj_jogring.h): its kind the unit type's */
    mdj_jog_t jog;
    mdj_out_t out;
    /* fb_rot_on: the unit's type is known, and so which way round the frames go. fb_two: there are two buffers. The
     * rest: the counters at their last line in the log (app_fb_log) */
    int fb_rot_on, fb_two;
    int64_t fb_log_us;
    uint32_t fb_flips0, fb_idle0, fb_whole0;
    uint64_t fb_sum0, fb_rows0, fb_spans0, fb_idleus0, fb_wholeus0;
    int64_t fb_t0_us, fb_iv0_us; /* with two buffers: when they began, and when the last line was */
    mdj_fb_t fb;
  } ui;

  /* nav: the browser, and the own stick's library. The main loop's alone: no other thread reads them. browse_remote:
   * the browser shows LINK's source, the other player's library (rlib, in lnk), not the own stick's (lib) */
  _Alignas(8) struct {
    int back_on;
    /* BACK is held (back_on): whether it has gone to the deck's screen, and when it was pressed */
    int back_long;
    int64_t back_t;
    int browse_remote, have_lib;
    mdj_lib_t lib;
    mdj_browse_t br;
    /* the order that lib's rows are in (app_lib_sorted), and the date of its file, for the info */
    uint8_t lib_srt;
    int64_t lib_mt;
    /* the cover of the selected row (app_browse_art) */
    uint32_t br_art_id;
    int br_art_ok;
    uint16_t br_art[MDJ_ART_BROWSE * MDJ_ART_BROWSE];
    /* the source's info, as it was read when it was opened (app_draw) */
    int info_n, info_ok;
    char info_l[6][40];
  } nav;

  /* lnk: the other player's stick (app_link.h): the player that is heard, its library, and the job that fetches it. The
   * main loop's, but for lj while that job runs. The main loop writes the request there before it starts the job: ip,
   * name, why, sort, path, and what we have already (have_prev, prev_*). The job writes mt, size, bytes, us, lib, msg,
   * noans and st, which are read after the join. asks goes to and fro through the pair, and so do ljob's words
   * (mdj_job.h) */
  _Alignas(8) struct {
    mdj_job_t ljob;
    /* the player that LINK would go to (app_link_pick) */
    uint32_t peer_ip;
    char peer_name[16];
    int64_t peer_seen_us;
    /* the library of the player at rlib_ip, in RAM, and the order that its rows are in */
    mdj_lib_t rlib;
    int have_rlib;
    uint32_t rlib_ip;
    int64_t rlib_mtime, rlib_size;
    uint8_t rlib_srt;
    /* link_lost: the player whose library we have is gone: silent for MDJ_LINK_LOST_US, and without an answer.
     * link_want: a library is to be fetched as soon as a player is heard. link_said: the log has told of this silence.
     * link_try_us: when the last job began (app_link_auto). link_msg: why there is no library to show */
    int link_lost, link_want, link_said;
    int64_t link_try_us;
    const char *link_msg;

    /* the job. why: LJ_WHY_*; noans: the other player did not answer; st: LJ_OK, LJ_FAIL or LJ_SAME */
    struct {
      uint32_t ip;
      char name[20];
      int have_prev, screen;
      uint32_t prev_ip;
      int64_t prev_mt, prev_size, mt, size, bytes;
      int64_t us;
      char path[300];
      mdj_lib_t lib;
      const char *msg;
      int why, noans, sort, st;
      /* the job asks for room for so many bytes, and the main loop answers with one of LJ_ROOM, LJ_NO_ROOM (through the
       * pair) */
      int asks;
    } lj;
  } lnk;

  /* proc: the process, and giving the unit back. handover: the reason, once that was asked for. The main loop's, but
   * for term, which the signal handler writes (on_term). main_th is written before any thread starts, and each that
   * reads over LINK reads it (app_link_wait) */
  _Alignas(8) struct {
    const char *volatile handover;
    volatile sig_atomic_t term;
    pthread_t main_th;
    int64_t hb_last_us, min_log_us; /* min_log_us: the minute's line (app_minute_log) */
    char hb_path[160];
    /* the files of MDJ_HEARTBEAT, above, and of MDJ_HANDOVER (app_shutdown) */
    char ho_path[160];
  } proc;

  /* rec: the two recorders of a session. The main loop's (their flags, their blocks and files), but for jr while it
   * records: the 1 ms reader stores into it under the deck lock, and the main loop puts its block in and takes it out
   * under it (mdj_jr_poll) */
  _Alignas(8) struct {
    /* the jog's recorder (mdj_jogrec.h): its records; the main loop's side of it, and when that last looked at the flag
     * files */
    mdj_jr_t jr;
    mdj_jr_poll_t jrp;
    int64_t jr_poll_us;
    /* what app_rec_gate has said: 1 and 2, the jog's recorder or the per-frame record waits for the other one; 4 and 8,
     * for a track above 44.1 kHz */
    int rec_said;
    /* the per-frame record (mdj_framerec.h): the ring; the frame that is being drawn; when it began, when the last one
     * did, when the threads were last asked for their counts, and in the simulator its time there. Then the counts as
     * that frame began, and in fr_last those at the last frame's flip */
    mdj_fr_t fr;
    mdj_fr_rec_t fr_cur;
    int64_t fr_t0, fr_prev_t, fr_sec_us, sim_fr_t;
    uint64_t fr_copy0;
    uint32_t fr_flips0;
    uint32_t fr_stops; /* the silent stop's count (mdj_engine.h) at the last frame; 0xffffffff: there was none */

    struct {
      uint32_t steps, dec_us, io_us, renders, under;
    } fr_last;
  } rec;

  /* inp: the input, the 1 ms reader's and the main loop's (mdj_reader.h). Under the deck lock: rd, the reader's state
   * and mailbox, which both write (mdj_reader.h says which words are whose); kd, shift_*, hatch and rot, written
   * where a record is acted on (app_rd_step: by the reader, or by the main loop where none runs); km and the
   * knobs' times, written by the main loop. fr_rd_ru_us is the reader's alone. All else is the main loop's. It sets
   * unit_type and npads before the reader starts, which reads npads */
  _Alignas(8) struct {
    int64_t fr_rd_ru_us; /* when the reader last counted for the per-frame record */
    /* the keys that are down. With SHIFT or without: as it was when the button went down (mdj_key_down) */
    uint64_t kd;
    /* the tap of SHIFT alone (app_rd_step): when it went down; whether something else was used meanwhile; whether it
     * has been seen up */
    int64_t shift_t_us;
    int shift_used, shift_seen_up;
    int npads, unit_type; /* how many HOT CUE buttons the unit has, and its type, as the driver gives it */
    int rd_thread;        /* there is a 1 ms reader */
    mdj_hatch_t hatch;    /* SHIFT and EJECT held (mdj_hatch.h) */
    /* the filter against the BROWSE knob's false counts (mdj_rotary.h), and how many the log has told of */
    mdj_rot_t rot;
    uint32_t rot_logged;
    /* the reader's counters at their last line in the log; the changes of the hot cue bank that have had their message;
     * the fader's level that was acted on */
    pthread_t rd_th;
    uint32_t rd_logged[2], rd_pace_logged[2], rd_bank_said, pitch_applied;
    int have_pitch; /* the fader has been read. (In the simulator only a record brings one) */
    /* the unit's type is known: each keymap made from here on has that type's own buttons and lights in it
     * (app_km_build) */
    int km_unit;
    /* the START and STOP TIME knobs, [0] and [1] (mdj_knob.h): their times, us, once a record has been read
     * (knob_have); the three knobs' raw bytes as last logged, and when */
    uint32_t knob_us[2];
    int knob_have;
    uint8_t knob_logged[3];
    int knob_said;
    int64_t knob_log_us;
    /* (only .pitch is read: the fader as it stands) */
    mdj_input_t in;
    mdj_keymap_t km;
    mdj_rd_t rd;
  } inp;

  /* net: BEAT SYNC and MASTER over Pro DJ Link, and the LINK port. The main loop's (app_sync_step), but
   *   sync, pl_onair and sum are written under the deck lock. The 1 ms reader asks sync whether PLAY is its own to act
   *   on, and tells it that a key went down (mdj_sync_touch);
   *   wait is under the deck lock too: PLAY, CUE and CALL ask it and end it, on the reader as well;
   *   pln's mailbox and counts are shared with the beat thread, and link's words with the file service's. Each word
   *   has one writer and goes through the pair, and the mailbox has a sequence word of its own (mdj_plnet.h,
   *   mdj_link.h). */
  _Alignas(8) struct {
    mdj_sync_t sync;
    /* true time (mdj_tclk.h; FINDINGS Addendum 100 §3): each time that sync is given is one, by app_true_us.
     * clock_log_us: when the log last told what was measured (0: not yet) */
    mdj_tclk_t tclk;
    int64_t clock_log_us;
    int link_open, link_serving;
    /* Pro DJ Link: the sockets and the beat thread */
    int pln_open, pln_failed;
    int64_t pln_retry_us;
    /* claim state last logged; our status counter; datagrams that did not parse; the mixer says our channel is on
     * air */
    int pl_state_was;
    uint32_t pl_packet, pl_bad;
    uint8_t pl_onair;
    int64_t pl_log_us;
    uint32_t pl_own_other; /* our own datagrams that came from another of our addresses: dropped (mdj_pl_own) */

    app_posted_t bt; /* the beat that was posted last */

    /* the beats that were never posted (app_beat_count): the beat posted last, when it was due, how long a beat was
     * then, the load and the jump it came after; and how many are missing between two that follow each other */
    struct {
      int64_t idx, due_us, beat_us;
      uint32_t load, jump, missed;
    } bn;

    int beat_prio_said; /* the beat thread's priority said in the log, once */
    int was_playing;    /* our deck played at the last pass (app_sync_drive) */

    /* our deck waits for the master's beat (app_sync_wait; how long still, the deck counts): until when at most (true
     * us; 0: it does not wait), until when for its own sound, if that is still to be read, and what started it
     * (app_start_t) */
    struct {
      int64_t by_us, sound_us;
      app_start_t how;
    } wait;

    /* our deck's beat (app_sync_drive): not judged before this kernel time (app_sync_judges); whether it ran by itself
     * at the last pass; the last jump of the deck we know of, and the load it is of (0: none); a hand has had the
     * platter, and it still turns; a loop runs beside the beat; SLIP was under way at the last pass; since when a skip
     * has been due (kernel time; 0: none is) */
    struct {
      int64_t from_us;
      int ran;
      uint32_t jump, load;
      int hand, beside, slips;
      /* SLIP has the deck beside its track, and it is let be. This is remembered, and not worked out at each pass: the
       * deck's place says how far beside it is, but not who took it there. What a hot cue or a loop did stays. What a
       * hand did, a scratch in a loop, goes back on the beat. FINDINGS Addendum 108 §11.4 */
      int elsewhere;
      int64_t due_us;
    } judge;

    int needs_beats; /* SYNC is on and the track has no beats: the message is due (app_sync_needs_beats) */
    /* our MDJ beacon: once a second, and at once when what it says changes */
    int64_t bc_due_us;
    uint32_t bc_sig;
    int64_t sync_log_us; /* sync log pacing */
    /* how well we follow (mdj_syncsum.h): the master measured (0: we follow none), and the ten seconds' figures */
    uint8_t sum_num;
    mdj_syncsum_t sum;
    /* the sockets and the beat thread's mailbox; our number's claim and the device table */
    mdj_plnet_t pln;
    mdj_pl_t pl;
    mdj_link_t link; /* the LINK port: the MDJ beacons, the file service */
  } net;

  /* trk: the loaded track as the main loop has it, and the write-back of its cue points. The main loop's alone:
   * app_ld_finish puts a load's result here, app_unload ends it. saved_gen it writes under the deck lock. (What is
   * decoded of the track is dec's, and the audio thread and the 1 ms reader act on the deck) */
  _Alignas(8) struct {
    int have_track;
    uint32_t rate, total;
    uint32_t cur_track_id; /* its row in the library; 0: a --track file */
    int track_remote;      /* it comes from the other player's stick: no cue points are written back */
    uint32_t synced_cue;   /* the CUE point whose sound was last made ready */
    /* TRACK SEARCH: the list the loaded track came from (mode 0 all tracks, 2 the playlist ts_pl) and its start (where
     * it loaded) */
    int ts_mode;
    uint32_t ts_pl, ts_start;
    char key_raw[16]; /* the loaded track's key as the library has it (re-formatted when KEY DISPLAY changes) */
    mdj_grid_t grid;
    /* the write-back of the cue points (app_save.h). The deck's cue_gen as it was last written, and last seen.
     * cue_lossy: how many entries a write would delete or change, and cue_damaged: how many of those are not as
     * rekordbox writes them. cue_other: another stick is in. saving_gen: the cue_gen that a save under way has (0:
     * there is none of this deck's). wb_off_gen: the load that has said WRITE-BACK OFF. heal_gen: the deck's cue_gen as
     * long as nothing but the track's old lists waits to be written, which the load has found (0: they are right), and
     * heals which ones, a bit for each (MDJ_OLD_* in mdj_anlz_write.h). cue_fail, heal_fail: how many writes have
     * failed in a row, of the DJ's changes and of old lists alone. The third is the last until the stick is mounted
     * anew, each for itself */
    uint32_t saved_gen, seen_gen, saving_gen, heal_gen;
    int64_t cue_change_us;
    int cue_write;
    int cue_saves, cue_save_errors, cue_fail, heal_fail;
    int cue_lossy, cue_damaged, cue_other, heals;
    uint32_t wb_off_gen;
    /* the loaded track's ANLZ files, the DAT and the EXT: paths, fingerprints (mdj_anlz_write.h) */
    mdj_anlz_file_t anlz[2];
    mdj_wave_t wave;
    mdj_ui_meta_t meta;
    mdj_cues_t cues;
  } trk;

  /* sv: what is written to the stick (app_save.h), by a job, one save at a time. The main loop's; but while the job
   * runs `now` and `locked` are the job's */
  _Alignas(8) struct {
    mdj_job_t job;
    /* the save that is under way, and the one that waits behind it (what 0: none). Their numbers so far, and the last
     * that is over. That one the loader's thread reads as well, through the pair (app_ld_t.after) */
    app_save_t now, next;
    uint32_t no, done;
    int locked; /* the kernel has made the stick read-only by itself */
    /* rw: the stick is still writable, for nobody could make it read-only again. That is due at rw_us once more, and if
     * it fails rw_back later. umount: it went while the job was at it, and is unmounted when that has ended */
    int rw, umount;
    int64_t rw_us, rw_back;
    /* the settings' tries that failed since the stick was mounted, and for which mount they count */
    int set_fails;
    unsigned set_mount;
    /* t0_us: the time that a next try counts from (the pass's). For the log: when it began, and how long the main loop
     * was held for it. slow: that it takes too long was said */
    int64_t t0_us, begun_us, held_us;
    int slow;
  } sv;

  /* load: a track's load, the main loop's side of it (app_loader.h). The main loop's alone, but for ldj, the job's
   * words, which go through the pair. loading is written under the deck lock, together with the reader's hold
   * (rd.ld) */
  _Alignas(8) struct {
    /* app_link_wait: its step runs right now; when the last one was, and how many there were */
    int pumping;
    int64_t pump_us;
    uint32_t pumps;
    /* ld_have_next: a newer load (ld_next) waits for the one under way to stop */
    int loading;
    mdj_job_t ldj;
    int ld_have_next;
    /* ld_sync: the main loop waits for the job right now. ld_waited: it did, for this load. Then for the load's line in
     * the log: when it began, the longest pass of the main loop, when the last pass was, and how many there were */
    int ld_sync, ld_waited;
    int64_t ld_t0, ld_gap_us, pass_us;
    uint32_t ld_passes, ld_p0;
    /* ld_chk: the load has not begun, the old track is still there (app_ld_t.check). Then for the load's line: how long
     * the main loop was held up as the load began, by the old track's unload in that, and as it ended */
    int ld_chk;
    int64_t ld_hold0_us, ld_unload_us, ld_hold1_us;
    /* the walk that takes its next step with the next pass (dir 0: none) */
    app_walk_t walk;
    /* the last walk that gave up after MDJ_WALK_MAX tracks, where it stood (dir 0: none), and the load it was of */
    app_walk_t rest;
    uint32_t rest_load;
    app_ld_t ld_next; /* the newer load that waits */
  } load;

  /* ldr: the load under way, which the main loop and the loader thread hand each other. The main loop writes the
   * request before it starts the job (ldj, in load). While the job runs all of it is the loader thread's, which writes
   * the result (app_ld_job), and the main loop reads only whose stick the track is on (remote). After the join it is
   * the main loop's again */
  _Alignas(8) struct {
    app_ld_t ld;
  } ldr;

  /* dec: the decoder, its window and its source. win and src belong to the thread that decodes: the loader's job
   * while a track loads, then the decoder thread, from app_ld_finish to app_unload. The main loop has them in the
   * simulator, and while neither runs. The audio thread reads win under the deck lock, through the deck, by the
   * window's own words (mdj_pcm.h). The main loop reads those as well, as hints, and has the cue points' sound made
   * ready through them (mdj_pcm_set_cues). It also writes dec_run, and mp3_reopen, which the decoder clears; src's
   * offline, once the stick is out; and mp3_path, while no thread decodes. Of dprio it writes back, kicks and the id of
   * a thread that has ended (mdj_decprio.h). fr_dec_ru_us is the decoder's own; what the log said last is the main
   * loop's */
  _Alignas(8) struct {
    int dec_run;             /* the decoder thread's stop word; 0: stop */
    volatile int mp3_reopen; /* the stick is back: the decoder opens the track's file anew */
    int64_t fr_dec_ru_us;    /* when it last counted for the per-frame record (app_dec_step) */
    /* its priority (mdj_decprio.h), and how many of its urgent stretches the log has told of */
    mdj_decprio_t dprio;
    uint32_t dprio_logged;
    pthread_t dec_th;
    mdj_pcm_t win;
    mdj_src_t src;           /* the loaded track's sound, of whatever kind (mdj_src.h) */
    char mp3_path[PATH_MAX]; /* the loaded track's path for the reopen */
  } dec;
} app_t;

/* the library that the browser shows: the own stick's, or the other player's */
__attribute__((noinline, unused)) static mdj_lib_t *app_lib(app_t *a) {
  return a->nav.browse_remote ? &a->lnk.rlib : &a->nav.lib;
}

/* is it there? (Where the link is lost the other player's stays in memory, but is not shown) */
__attribute__((noinline, unused)) static int app_have_lib(app_t *a) {
  return a->nav.browse_remote ? a->lnk.have_rlib && !a->lnk.link_lost : a->nav.have_lib;
}

/* what the paths of a library's row begin with: the mount, or /@link, which leads to the other player (mdj_fopen.h) */
static const char *app_root(app_t *a, int remote) {
  return remote ? "/@link" : a->usb.stick;
}

MDJ_NEEDS_DECK_LOCK
static void app_key_sync_update(app_t *a);
static void app_link_auto(app_t *a, int64_t now);
static void app_toast(app_t *a, const char *msg);
static int app_ip_alive(app_t *a, uint32_t ip);
__attribute__((noinline, unused)) static int64_t app_now(app_t *a);
_Static_assert(MDJ_TCLK_FRAMES == MDJ_OUT_RATE, "mdj_tclk.h counts the DAC's frames at mdj_engine.h's rate");

/* the source frame that is at the DAC at kernel time `now`, by the output clock: that knows what was written, and how
 * far the driver has come (mdj_outclock.h). While it has nothing to say, as the PCM starts or a deck has just been
 * loaded, it is the frame that the deck has rendered less the buffer's average depth. sync_trim_us comes off, which is
 * what the DAC adds after the buffer; it is a true time. The clock counts in kernel time, so at mdj_tclk_rate, not at
 * 44,100 (FINDINGS Addendum 100 §3). Past the end of a loop that runs it is folded back into the loop */
static uint32_t app_dac_pos_at(app_t *a, const mdj_deck_t *d, int64_t now) {
  uint32_t pos = mdj_deck_heard_pos(d);
  if (!d->clk.playing)
    return pos;
  /* source frames per output frame, Q16 */
  int64_t sf = d->clk.rate_q32 < 0 ? 0 : (((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16);
  int64_t trim = (int64_t)a->cfg.set.sync_trim_us * MDJ_OUT_RATE / 1000000; /* output frames */
  uint32_t p;
  int64_t r;
  if (mdj_oc_dac(&a->au.oc, a->dk.oc_gen, now, mdj_tclk_rate(&a->net.tclk), &p))
    r = (int64_t)p - ((trim * sf) >> 16);
  else
    r = (int64_t)pos - ((((int64_t)MDJ_LOAD(a->au.au_lat_frames) + trim) * sf) >> 16);
  if (r < 0)
    r = 0;
  if (d->loop_active && d->loop_out != MDJ_NOCUE && d->loop_out > d->loop_in && r >= (int64_t)d->loop_out)
    r = d->loop_in + (r - d->loop_in) % (d->loop_out - d->loop_in);
  return (uint32_t)r;
}

static uint32_t app_dac_pos(app_t *a, const mdj_deck_t *d) {
  return app_dac_pos_at(a, d, app_now(a));
}

/* a piece of a period as the output clock records it: the source frame it begins with, how many output frames it has,
 * and how many source frames go by in one of those, Q16 */
typedef struct {
  uint32_t h0, n;
  int32_t sf;
} app_oc_piece_t;

/* a jump that waited for its place in the beat was made inside the period (mdj_jump_make): two pieces too, the second
 * from where it landed, so that the beat there is heard, and sent, at its time. (A key's jump comes between two
 * periods) */
static int app_oc_jumped(const mdj_deck_t *d, uint32_t h0, uint32_t n, app_oc_piece_t *pc) {
  const int32_t pace = (int32_t)(((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16);
  const uint32_t at = d->jump.at;
  pc[0].h0 = h0;
  pc[0].n = at;
  pc[0].sf = pace;
  pc[1].h0 = d->jump.landed;
  pc[1].n = n - at;
  pc[1].sf = pace;
  return 2;
}

/* a deck that BEAT SYNC kept silent (mdj_quiet_pre) stood so many frames, and set out then: two pieces too, or one that
 * stands */
static int app_oc_quiet(const mdj_deck_t *d, uint32_t h0, uint32_t n, app_oc_piece_t *pc) {
  if (d->quiet_was >= n)
    return 1;
  pc[0].n = d->quiet_was;
  pc[1].h0 = h0;
  pc[1].n = n - d->quiet_was;
  pc[1].sf = (int32_t)(((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16);
  return 2;
}

/* the period that was just rendered, in one piece or two (pc); returns how many. h0: the frame heard before it. Its
 * pace is measured, from that frame to the one after it: with MASTER TEMPO or KEY SHIFT the stretcher reads the source
 * at another pace than the tempo that is heard, and a nudge or a ramp moves it too. Where the period held a jump or a
 * loop's turn it is the tempo. Two pieces where the playhead stood before a loop and was pulled onto its in-point
 * inside the period, as by an auto loop that snaps to the next beat: so the beat there gets its right time */
static int app_oc_period(const mdj_deck_t *d, uint32_t h0, uint32_t n, int jumped, app_oc_piece_t *pc) {
  pc[0].h0 = h0;
  pc[0].n = n;
  pc[0].sf = 0;
  if (!d->clk.playing || !n)
    return 1;
  if (d->quiet_was)
    return app_oc_quiet(d, h0, n, pc);
  if (d->jump.at < n)
    return app_oc_jumped(d, h0, n, pc);
  uint32_t h1 = mdj_deck_heard_pos(d);
  int64_t nom = ((int64_t)d->clk.pitch_q16 * d->clk.base_q16) >> 16;
  if (d->clk.rate_q32 < 0)
    nom = -nom;
  int64_t dh = (int64_t)h1 - (int64_t)h0, want = (nom * (int64_t)n) >> 16, tol = (int64_t)n / 2 + 64;
  if (!jumped && dh - want <= tol && want - dh <= tol) {
    pc[0].sf = (int32_t)((dh * 65536) / (int64_t)n);
    return 1;
  }
  pc[0].sf = (int32_t)nom;
  if (nom > 0 && d->loop_active && d->loop_out != MDJ_NOCUE && h0 < d->loop_in && h1 >= d->loop_in &&
      h1 < d->loop_out) {
    /* pulled onto the in-point */
    int64_t m = (((int64_t)h1 - d->loop_in) << 16) / nom;
    /* pulled at the period's start: all of it from the in-point on */
    if (m >= (int64_t)n) {
      pc[0].h0 = (uint32_t)((int64_t)h1 - ((nom * (int64_t)n) >> 16));
      return 1;
    }
    if (m > 0) {
      pc[0].n = n - (uint32_t)m;
      pc[1].h0 = d->loop_in;
      pc[1].n = (uint32_t)m;
      pc[1].sf = (int32_t)nom;
      return 2;
    }
  }
  return 1;
}

/* records those pieces. The first w frames of the period have reached the queue: a short write drops the rest. The
 * audio thread and the simulator both come through here, so a simulation records what the unit would */
static void app_oc_record(mdj_oc_t *oc, const app_oc_piece_t *pc, int np, uint32_t w, int loop, uint32_t ls,
                          uint32_t le, uint32_t g) {
  for (int i = 0; i < np && w; i++) {
    uint32_t n = pc[i].n < w ? pc[i].n : w;
    mdj_oc_block(oc, pc[i].h0, pc[i].sf, n, loop, ls, le, g);
    w -= n;
  }
}

/* output frames from kernel time `now` until a change made then is heard (BEAT SYNC aims the deck that far ahead:
 * app_sync_aim): the output clock's lead, or the buffer's average. With audio_rewind on as well: the queue is left
 * alone for the sync's own jumps (jump_soft) */
static int64_t app_out_lead_at(app_t *a, int64_t now) {
  const int64_t average = (int64_t)MDJ_LOAD(a->au.au_lat_frames);
  const int64_t trim = (int64_t)a->cfg.set.sync_trim_us * MDJ_OUT_RATE / 1000000;
  return mdj_oc_lead(&a->au.oc, now, mdj_tclk_rate(&a->net.tclk), average) + trim;
}

/* the tempo range, Q16 (0.06 x 65536 for +-6 %): the fader's; an armed tempo takeover gives way at its end */
static int32_t app_range_q16(const app_t *a) {
  return (int32_t)(65536 * PITCH_RANGES[a->cfg.range_i] / 100);
}

/* ---------- giving the unit back ---------- */
static app_t *g_app; /* for the signal handler */

/* (a relaxed store: one instruction, signal-safe) */
static void on_term(int sig) {
  (void)sig;
  if (g_app) {
    g_app->proc.term = 1;
    MDJ_STORE(g_app->au.run, 0);
  }
}

/* the file the checker's watchdog looks for: re-created when missing, at most once a second */
static void app_heartbeat(app_t *a) {
  if (!a->proc.hb_path[0])
    return;
  int64_t t = mdj_now_us();
  if (t - a->proc.hb_last_us < 1000000)
    return;
  a->proc.hb_last_us = t;
  if (access(a->proc.hb_path, F_OK) != 0) {
    int fd = open(a->proc.hb_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
      close(fd);
  }
}

/* the log is a file in RAM: /tmp is ramfs on the unit, and nothing but the memory bounds it. The checker begins a new
 * one with each run, and a run's own is cut here. (stdout and stderr share one O_APPEND file) */
#define MDJ_LOG_CAP (1L << 20)

static void app_log_cap(void) {
  struct stat st;
  if (fstat(2, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= MDJ_LOG_CAP)
    return;
  if (ftruncate(2, 0) == 0) {
    lseek(2, 0, SEEK_SET);
    fprintf(stderr, "log: more than %ld bytes in this run: truncated\n", MDJ_LOG_CAP);
  }
}

/* is `path` a mount point? 1: yes; 0: no, its device is its parent's, as after a lazy unmount; -1: nobody can tell, for
 * a stat failed. Only a clear answer is acted on: a remount after a -1 would lay a new mount over the live one every
 * second */
static int path_is_mountpoint(const char *path) {
  char parent[300];
  snprintf(parent, sizeof parent, "%s/..", path);
  struct stat s1, s2;
  if (stat(path, &s1) != 0 || stat(parent, &s2) != 0)
    return -1;
  return s1.st_dev != s2.st_dev;
}

/* asks the main loop to leave with 42, which it does without the deck lock. Who asks: mdj_hatch.h, app_mount_stick */
static void app_request_handover(app_t *a, const char *why) {
  if (!a->proc.handover) {
    a->proc.handover = why;
    MDJ_STORE(a->au.run, 0);
  }
}

/* ---------- the RAM figures; a file read whole ---------- */
/* the process's memory, for the log: "rss 13412 kB (peak 13840 kB)", from /proc/self/status. The unit has 64 MB and no
 * swap. Empty where there is no /proc */
static const char *mem_str(void) {
  static char s[64];
  s[0] = 0;
  FILE *f = fopen("/proc/self/status", "r");
  if (!f)
    return s;
  char ln[128];
  long rss = -1, hwm = -1, lck = 0;
  while (fgets(ln, sizeof ln, f)) {
    if (!strncmp(ln, "VmRSS:", 6))
      rss = atol(ln + 6);
    else if (!strncmp(ln, "VmHWM:", 6))
      hwm = atol(ln + 6);
    else if (!strncmp(ln, "VmLck:", 6))
      lck = atol(ln + 6);
  }
  /* (locked: mlockall holds. VmLck counts pages that are only reserved as well, so rss is the figure) */
  fclose(f);
  if (rss >= 0)
    snprintf(s, sizeof s, ", rss %ld kB (peak %ld kB)%s", rss, hwm, lck > 0 ? ", locked" : "");
  return s;
}

static uint64_t app_ram_sum(const app_t *a, int points); /* (app_loadjob.h) */

/* RAM, the simulator's: what the process holds, the most that it held, what is locked, and what the player counts for
 * itself (app_ram_sum). VmLck counts a locked mapping whole, filled or not, so rss is the RAM */
static void app_ram_report(const app_t *a, const char *label) {
  long rss = -1, hwm = -1, lck = -1;
  FILE *f = fopen("/proc/self/status", "r");
  if (f) {
    char ln[128];
    while (fgets(ln, sizeof ln, f)) {
      if (!strncmp(ln, "VmRSS:", 6))
        rss = atol(ln + 6);
      else if (!strncmp(ln, "VmHWM:", 6))
        hwm = atol(ln + 6);
      else if (!strncmp(ln, "VmLck:", 6))
        lck = atol(ln + 6);
    }
    fclose(f);
  }
  fprintf(stderr, "ram: %s: rss %ld kB, peak %ld kB, locked %ld kB; counted %ld kB\n", label && *label ? label : "-",
          rss, hwm, lck, (long)(app_ram_sum(a, MDJ_PCM_POINTS) >> 10));
}

/* why the last slurp failed (errno): absent, there but unreadable, or (EFBIG) longer than was asked for */
static int slurp_err;

/* a file of the track in memory, at most max bytes of it (mdj_file_whole) */
static uint8_t *slurp(const char *p, uint64_t max, uint64_t *n) {
  uint8_t *d = mdj_file_whole(p, max, n);
  if (!d)
    slurp_err = errno;
  return d;
}

/* ---------- the threads' priorities and counts, the decoder thread ---------- */
/* one core for all of them. The audio thread runs in real time, so neither the screen nor the decoder can delay a
 * period. The decoder is niced, and hurries while its window is about to run out (mdj_decprio.h). The main loop is an
 * ordinary thread. A refusal is no error: in the simulator, and without root, they all stay ordinary */
#define MDJ_AUDIO_PRIO 50 /* the audio thread's SCHED_FIFO priority */
/* what the kernel answered the audio thread, which alone writes it: 0 not asked yet, 1 granted, else the error,
 * negated. The decoder frees the sound kept at a cue point only while it is 1 (dec_thread gives it to the window). The
 * audio thread reads that sound without a lock, and on one core no ordinary thread runs inside one of its renders, as
 * long as it runs in real time. SAFETY D5 */
static volatile int g_au_fifo;

static void thread_prio_audio(void) {
  struct sched_param sp = {.sched_priority = MDJ_AUDIO_PRIO};
  int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
  MDJ_STORE(g_au_fifo, e ? -e : 1);
}

/* says a refusal, once */
static void app_au_rt_say(void) {
  static int said;
  int v = MDJ_LOAD(g_au_fifo);
  if (v >= 0 || said)
    return;
  said = 1;
  fprintf(stderr,
          "audio: SCHED_FIFO %d refused (%s): the cue parts stay 0.544 s, no buffer it reads is freed (SAFETY D5)\n",
          MDJ_AUDIO_PRIO, strerror(-v));
}

_Static_assert(MDJ_RD_PRIO > 0 && MDJ_RD_PRIO < MDJ_AUDIO_PRIO,
               "the 1 ms reader runs below the audio thread (mdj_reader.h; FINDINGS Addendum 78 §12)");
_Static_assert(MDJ_BEAT_PRIO > MDJ_RD_PRIO && MDJ_BEAT_PRIO < MDJ_AUDIO_PRIO,
               "the beat thread runs between the two (mdj_plnet.h; FINDINGS Addendum 100 §5)");

/* the per-frame record's counts (mdj_framerec.h), each written by one thread, and read by the main loop as single words
 * while it records. The thread that decodes: its steps, the time they took and how much of it went into reading the
 * stick, us, the kind of the last one (MDJ_PCM_K_*), and once a second app_fr_ru's. The audio thread: the periods that
 * it rendered, and the longest of them, us, with the wait for the deck lock in it (the main loop takes that by an
 * exchange). No lock, no allocation and no print there (SAFETY D5) */
static struct {
  volatile uint32_t steps, dec_us, io_us, kind, ru[3];
} g_fr_dec;

static struct {
  volatile uint32_t renders, max_us;
} g_fr_au;

/* app_fr_ru's of the 1 ms reader [0] and of the audio thread [1], each written by that thread */
static volatile uint32_t g_fr_ru[2][3];

/* what this thread itself has used, into its three words: the context switches that it did not ask for, those that it
 * did, its time on the processor, ms. getrusage takes no lock that the thread could wait for, so the 1 ms reader and
 * the audio thread may call this as well, once a second, outside the deck lock (SAFETY D5) */
static void app_fr_ru(volatile uint32_t *w) {
  struct rusage u;
  if (getrusage(RUSAGE_THREAD, &u))
    return;
  MDJ_STORE(w[0], (uint32_t)u.ru_nivcsw);
  MDJ_STORE(w[1], (uint32_t)u.ru_nvcsw);
  MDJ_STORE(w[2], (uint32_t)((u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000 +
                             (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000));
}

/* once a track: its FLAC is damaged, and where a part is missing the DJ hears silence. The log does not say which track
 * it is */
static void app_dec_damaged(app_t *a) {
  mdj_src_t *s = &a->dec.src;
  if (s->kind != MDJ_SRC_FLAC || s->flac.silent_at < 0)
    return;
  fprintf(stderr, "decoder: the track's FLAC is damaged: silence where a part of it is missing, first at %u s\n",
          (unsigned)(s->flac.silent_at / s->rate));
  s->flac.silent_at = -2;
}

/* one step of the decoder. Where the stick is back, the track's file is opened anew here, by the one thread that reads
 * it */
static int app_dec_step(app_t *a) {
  app_dec_damaged(a);
  if (a->dec.mp3_reopen) {
    /* (it goes on where it was; -1: the next piece of what is kept in front of a cue point looks for its place
     * first) */
    a->dec.mp3_reopen = 0;
    a->dec.win.pr_pos = -1;
    if (mdj_src_reopen(&a->dec.src, a->dec.mp3_path) == 0)
      fprintf(stderr, "usb: track reopened, decoding resumes\n");
    else
      fprintf(stderr, "usb: %s is not on this stick, the loaded track stays offline\n", a->dec.mp3_path);
  }
  if (!MDJ_LOAD(g_fr_on))
    return mdj_pcm_fill_step(&a->dec.win);
  int64_t t0 = mdj_now_us();
  uint32_t io0 = g_src_io_us;
  int r = mdj_pcm_fill_step(&a->dec.win);
  int64_t t1 = mdj_now_us();
  MDJ_STORE(g_fr_dec.steps, g_fr_dec.steps + 1);
  MDJ_STORE(g_fr_dec.dec_us, g_fr_dec.dec_us + (uint32_t)(t1 - t0));
  MDJ_STORE(g_fr_dec.io_us, g_fr_dec.io_us + (g_src_io_us - io0));
  MDJ_STORE(g_fr_dec.kind, (uint32_t)(r ? a->dec.win.kind : MDJ_PCM_K_IDLE));
  /* (app_fr_ru asks for the thread it runs on: the decoder's own) */
  if (!a->simu.sim && t1 - a->dec.fr_dec_ru_us >= 1000000) {
    a->dec.fr_dec_ru_us = t1;
    app_fr_ru(g_fr_dec.ru);
  }
  return r;
}

static app_t *g_link_app; /* (app_link.h: the player, for what is asked without it) */

/* a long search in the track's source asks whether to go on (mdj_src.h, stopped): not once this thread is to end, as
 * the main loop waits for it then */
static int app_dec_stopped(void) {
  return !MDJ_LOAD(g_link_app->dec.dec_run);
}

/* the decoder thread: from app_ld_finish to app_unload it fills the window, step by step, and rests for 2 ms where
 * there is nothing to do */
static void *dec_thread(void *arg) {
  app_t *a = arg;
  mdj_pcm_t *w = &a->dec.win;
  /* (the sound kept at a cue point is freed only while the audio thread runs in real time: g_au_fifo) */
  w->rt = &g_au_fifo;
  mdj_decprio_init(&a->dec.dprio, (int)syscall(SYS_gettid));
  a->dec.dprio.near = w->near; /* (the window's near margin) */
  a->dec.src.stopped = app_dec_stopped;
  while (MDJ_LOAD(a->dec.dec_run)) {
    /* (its priority for what is decoded: mdj_decprio.h) */
    mdj_decprio_update(&a->dec.dprio, mdj_pcm_urgent(w), w->want, w->base, w->len, w->total, w->behind_lo,
                       w->keep_behind);
    if (!app_dec_step(a))
      usleep(2000);
  }
  return 0;
}

#include "dj/app_load.h" /* the stick's writes (remounts, settings, cues); a track loaded, and what asks for one */

#include "dj/app_sync.h" /* the deck's actions, BEAT SYNC, Pro DJ Link, the network step, act_key */

#include "dj/app_audio.h" /* the audio thread, its lines, the self-tuning */

#include "dj/app_screen.h" /* the screens, the diagnostics, the per-frame record, the jog display, the LEDs */

#include "dj/app_link.h" /* the other player's stick, the sources, the browser */

#include "dj/app_input.h" /* the 1 ms reader, the main loop's pass over the keys, the jog recorder */

/* --audio wins over what a stick's settings say, each time that some are read */
static void app_audio_cli(app_t *a) {
  if (!a->au.audio_cli)
    return;
  mdj_settings_put(&a->cfg.set, "audio_period", a->au.cli_period);
  mdj_settings_put(&a->cfg.set, "audio_periods", a->au.cli_periods);
  if (a->au.cli_rewind >= 0)
    a->cfg.set.audio_rewind = !!a->au.cli_rewind;
  a->cfg.set.audio_tune = 0;
}

/* ---------- the stick ---------- */
/* where the stick's block devices are listed. MDJ_SYSBLOCK is for the tests on a computer, which must never see the
 * disks of that computer, let alone mount them. (MDJ_NODEDIR does the same for nodedir, app_stick.h, the folder that
 * the checker uses as well) */
static const char *sysblock(void) {
  const char *e = getenv("MDJ_SYSBLOCK");
  return e && *e ? e : "/sys/block";
}

#include "dj/app_stick.h" /* the stick mounted, probed, gone */

/* ---------- one pass of the main loop ---------- */
/* what the main loop keeps from one pass to the next */
typedef struct {
  int kfd;                           /* /dev/keyb, or -1 */
  int64_t last, last_ui, last_stick; /* when that was last read, the last frame begun, the stick last looked at */
  int frame;                         /* the frames drawn */
} app_loop_t;

/* the screen's part of a pass: a frame where one is due, with every fourth the lights, or with each while one of them
 * blinks fast; and once a minute the log's line about the frames. The next one is due 40 ms after the last at the
 * earliest, or 33.3 where the panel's refresh has been measured (mdj_fb.h). DECISIONS Q130 */
MDJ_TAKES_DECK_LOCK
static void app_pass_screen(app_t *a, app_loop_t *l, int64_t t) {
  if (!a->ui.have_fb)
    return;
  if (mdj_fb_due(&a->ui.fb, t, l->last_ui)) {
    l->last_ui = t;
    app_draw(a, &a->ui.fb);
    mdj_fb_flip(&a->ui.fb);
    if ((l->frame++ & 3) == 0 || a->ui.lamp_fast)
      app_leds(a);
    /* the refresh measured again, right after this frame's flip, while no track plays, and in the first 5 minutes only.
     * Such a pass takes about 38.5 ms, and 47 ms on a busy unit. DECISIONS Q202 */
    app_fb_retry(a, t);
    if (a->rec.fr.on)
      app_fr_end(a, &a->ui.fb);
  }
  if (t - a->ui.fb_log_us > 60000000) {
    a->ui.fb_log_us = t;
    app_fb_log(a, 0);
  }
}

/* a pass from behind the keys on: what the music and the screen need. t: the time of this pass. What comes before it,
 * and what only a unit does, is app_unit_pass */
MDJ_TAKES_DECK_LOCK
static void app_pass(app_t *a, app_loop_t *l, int64_t t) {
  app_stick_dry(a);
  app_track_ended(a);
  app_sync_step(a, t); /* (BEAT SYNC, Pro DJ Link, the LINK port) */
  app_link_poll(a);    /* the LINK library job's result, when it is done */
  app_toast_step(a);   /* a message that had to wait */
  app_pass_screen(a, l, t);
  /* (the other lines of each minute) */
  if (t - a->proc.min_log_us > 60000000) {
    a->proc.min_log_us = t;
    app_minute_log(a);
    app_mirror_log(a);
  }
  if (t - a->ui.last_jog_us > 40000) {
    a->ui.last_jog_us = t;
    app_jog(a, t);
  }
  app_save_poll(a);
  if (a->cfg.set.dirty && t - a->cfg.set.dirty_since_us > 2000000 && app_save_may(a, t - a->cfg.set.dirty_since_us))
    app_settings_flush(a);
  if ((l->frame & 15) == 0)
    app_cue_tick(a, t);
  app_audio_step(a, t); /* (a longer buffer after an underrun) */
  app_au_lost_show(a);  /* (no sound: the screen says so for as long as that lasts) */
  /* (what the audio thread has said, for it never prints; that it was refused its priority; how many lines the reader
   * did not print) */
  app_au_take();
  app_au_rt_say();
  app_rd_say();
  /* (the decoder is made to hurry at once, and not only after its step) */
  if (MDJ_LOAD(a->dec.dec_run))
    mdj_decprio_kick(&a->dec.dprio, mdj_pcm_urgent(&a->dec.win), a->dec.win.want, a->dec.win.base, a->dec.win.len,
                     a->dec.win.total);
}

/* what the call says (this file's head, and app_sim.h's) */
typedef struct {
  const char *keyb, *vfd, *fbdev, *tty0, *pcm, *pcm2; /* the devices */
  const char *settings;                               /* --settings */
  const char *sim_out, *sim_script;                   /* --sim */
  const char *mp3, *dat, *ext;                        /* --track */
  int unit;                                           /* --unit was given */
} app_call_t;

#include "dj/app_sim.h" /* the simulator: a script played against all of this, on a computer */

/* ---------- what only a unit does: its passes, its way out, its start ---------- */
/* every 100 ms the flag files in /tmp: the jog's recorder, the per-frame record */
MDJ_TAKES_DECK_LOCK
static void app_unit_flags(app_t *a, int64_t t) {
  if (t - a->rec.jr_poll_us < 100000)
    return;
  a->rec.jr_poll_us = t;
  app_jogrec_poll(a, access(MDJ_JR_FLAG, F_OK) == 0, MDJ_JR_OUT);
  app_framerec_poll(a, access(MDJ_FR_FLAG, F_OK) == 0, MDJ_FR_OUT);
}

/* every second the stick: is it out, has it been unmounted (Gemini's cdmp_supervisor does that when EJECT is held for
 * long: mdj_hatch.h), is there one at last? And the log's size */
MDJ_TAKES_DECK_LOCK
static void app_unit_stick(app_t *a, app_loop_t *l, int64_t t) {
  if (t - l->last_stick <= 1000000)
    return;
  l->last_stick = t;
  if (a->usb.stick_present && !app_stick_probe(a))
    app_stick_gone(a);
  else if (a->sv.job.running) {
    /* (a save is at work on the stick. Mounted now, this one again or another, it would go on in the new mount) */
  } else if (a->usb.stick_present && a->usb.stick_dev[0] && path_is_mountpoint(a->usb.stick) == 0)
    app_stick_remount(a);
  else if (!a->nav.have_lib)
    app_mount_stick(a);
  app_log_cap();
}

/* one pass of the main loop on the unit, and its rest of 2 ms. The simulator has a pass of its own around app_pass
 * (app_sim_pass): it reads no device, looks for no stick and cuts no log */
MDJ_TAKES_DECK_LOCK
static void app_unit_pass(app_t *a, app_loop_t *l) {
  const int64_t t = mdj_now_us();
  /* (what the reader has posted; where there is none, first a read) */
  app_input_pass(a, l->kfd, t, &l->last);
  app_unit_flags(a, t);
  app_unit_stick(a, l, t);
  app_heartbeat(a);
  app_pass(a, l, t);
  usleep(2000);
}

/* the player's one way out: the hand-over is noted, the outputs are muted, the changed cue points and the settings are
 * written, and the stick is let go, for the stock app mounts it itself on /tmp/0. Then _exit. No thread is joined, for
 * one that is stuck in the driver would hang the hand-over. And nothing is freed: the audio thread would crash on a
 * deck that is gone, and the checker would start the player again. FINDINGS Addendum 42 */
MDJ_TAKES_DECK_LOCK
static void app_shutdown(app_t *a, int code, const char *why) {
  MDJ_STORE(a->au.run, 0);
  /* (from here on the 1 ms reader acts on nothing, for it looks at this under the lock. It is not joined) */
  pthread_mutex_lock(&a->dk.mx);
  MDJ_STORE(a->inp.rd.stop, 1);
  pthread_mutex_unlock(&a->dk.mx);
  /* the hand-over is noted before anything that can hang or crash. The checker reads this file and not only the exit
   * code, so a shutdown that dies in a write still ends in the stock app */
  if (code == 42 && a->proc.ho_path[0]) {
    int fd = open(a->proc.ho_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      char m[200];
      int n = snprintf(m, sizeof m, "%s\n", why);
      if (write(fd, m, (size_t)(n < (int)sizeof m ? n : (int)sizeof m - 1)) < 0) {
      }
      close(fd);
    }
  }
  app_au_take(); /* the audio thread's lines so far, before the exit's (mdj_aulog.h) */
  fprintf(stderr, "exit %d: %s\n", code, why);
  if (a->ui.have_out)
    mdj_out_ext_mute(&a->ui.out, 1);
  if (code == 42 && a->ui.have_fb) {
    app_toast(a, "STARTING STOCK FIRMWARE");
    app_draw(a, &a->ui.fb);
    mdj_fb_flip(&a->ui.fb);
  }
  /* two buffers: fb0 left on show, the driver's record agreeing, its mapping and node let go */
  mdj_fb_hand_back(&a->ui.fb);
  /* the copy's cost over this run */
  if (a->ui.have_fb)
    app_fb_log(a, 1);
  app_save_end(a);
  /* a LINK library still loading: asked to stop, waited for at most 3 s (it ends with the process if it has not), its
   * RAM copy removed */
  if (a->lnk.ljob.running) {
    mdj_job_cancel(&a->lnk.ljob);
    for (int i = 0; i < 300 && mdj_job_busy(&a->lnk.ljob); i++)
      usleep(10000);
    unlink(a->lnk.lj.path);
  }
  /* (no sync(), SAFETY C1: each write above has brought itself to the stick, and the kernel syncs the stick once its
   * last user has gone) */
  if (path_is_mountpoint(a->usb.stick) == 1)
    umount2(a->usb.stick, MNT_DETACH);
  if (a->proc.hb_path[0])
    unlink(a->proc.hb_path);
  app_au_take(); /* and its last ones, if it got there (no join) */
  /* (not fflush(NULL): that takes the lock of every open file, and a thread that reads over LINK may hold one) */
  fflush(stdout);
  fflush(stderr);
  _exit(code);
}

/* the player's state, with nothing read yet */
static app_t *app_new(void) {
  app_t *a = calloc(1, sizeof *a);
  MDJ_STORE(a->au.run, 1);
  /* the deck lock inherits priority: the audio thread waits for it once a period, and whoever holds it must not be
   * pushed aside meanwhile. Where that is refused it is a plain lock */
  pthread_mutexattr_t at;
  pthread_mutexattr_init(&at);
#if defined(PTHREAD_PRIO_INHERIT) || defined(__GLIBC__) /* musl: a macro; glibc: an enum constant */
  pthread_mutexattr_setprotocol(&at, PTHREAD_PRIO_INHERIT);
#endif
  if (pthread_mutex_init(&a->dk.mx, &at) != 0)
    pthread_mutex_init(&a->dk.mx, 0);
  pthread_mutexattr_destroy(&at);
  a->dk.pitch_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  mdj_rd_init(&a->inp.rd);
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t)); /* the UI's copy of the deck (app_draw) */
  mdj_settings_defaults(&a->cfg.set);
  snprintf(a->usb.stick, sizeof a->usb.stick, "/tmp/0");
  mdj_keymap_default(&a->inp.km);
  /* (no button is down before the first record. A record of zeros would be the button that reads 0 on the first
   * ladder) */
  mdj_input_idle(&a->inp.in);
  return a;
}

/* reads the call into c, and what it says of the state right into that. 0, or what main gives back: 2, it is wrong */
static int app_call_read(app_t *a, int argc, char **argv, app_call_t *c) {
  *c = (app_call_t){.keyb = "/dev/keyb", .vfd = "/dev/vfd", .fbdev = "/dev/fb0", .tty0 = "/dev/tty0"};
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--stick") && i + 1 < argc)
      snprintf(a->usb.stick, sizeof a->usb.stick, "%s", argv[++i]);
    else if (!strcmp(argv[i], "--keyb") && i + 1 < argc)
      c->keyb = argv[++i];
    else if (!strcmp(argv[i], "--vfd") && i + 1 < argc)
      c->vfd = argv[++i];
    else if (!strcmp(argv[i], "--fb") && i + 1 < argc)
      c->fbdev = argv[++i];
    else if (!strcmp(argv[i], "--tty0") && i + 1 < argc)
      c->tty0 = argv[++i];
    else if (!strcmp(argv[i], "--pcm") && i + 1 < argc)
      c->pcm = argv[++i];
    else if (!strcmp(argv[i], "--pcm2") && i + 1 < argc)
      c->pcm2 = argv[++i];
    else if (!strcmp(argv[i], "--sim") && i + 2 < argc) {
      /* the simulator's sound goes into a file or to /dev/null (char 1:3), never to an MTD or other memory device
       * (SAFETY C1) */
      a->simu.sim = 1;
      c->sim_out = argv[++i];
      c->sim_script = argv[++i];
      struct stat so;
      if (stat(c->sim_out, &so) == 0 && mdj_dev_forbidden(so.st_mode, so.st_rdev) &&
          !(S_ISCHR(so.st_mode) && so.st_rdev == makedev(1, 3))) {
        fprintf(stderr, "--sim %s: %s device %u:%u, an MTD or memory device: refused, nothing written to it\n",
                c->sim_out, S_ISBLK(so.st_mode) ? "block" : "char", (unsigned)major(so.st_rdev),
                (unsigned)minor(so.st_rdev));
        return 2;
      }
    } else if (!strcmp(argv[i], "--shots") && i + 1 < argc)
      a->simu.shots = argv[++i];
    else if (!strcmp(argv[i], "--track") && i + 3 < argc) {
      c->mp3 = argv[++i];
      c->dat = argv[++i];
      c->ext = argv[++i];
    } else if (!strcmp(argv[i], "--gapless"))
      a->cfg.set.trim_mode = MDJ_MP3_TRIM_GAPLESS;
    else if (!strcmp(argv[i], "--settings") && i + 1 < argc)
      c->settings = argv[++i];
    else if (!strcmp(argv[i], "--save-cues")) {
      /* (the simulator writes cue points back: with --track always, on a stick where MDJ_READONLY and cue_write let
       * it) */
      a->trk.cue_write = 1;
      a->simu.sim_save_cues = 1;
    } else if (!strcmp(argv[i], "--mlock"))
      /* (the simulator's. The unit always does it, below) */
      a->simu.sim_mlock = 1;
    else if (!strcmp(argv[i], "--net") && i + 1 < argc) {
      /* (the simulator on a real network, that of the interface "eth0" in the folder SYSNET) */
      const char *sn = argv[++i];
      if (a->net.link_open) {
        fprintf(stderr, "--net and --link-serve do not go together\n");
        return 2;
      }
      if (mdj_link_open(&a->net.link, MDJ_LINK_UDP, 0, sn, 0, "MDJ sim") != 0) {
        fprintf(stderr, "--net: udp %d: %s\n", MDJ_LINK_UDP, strerror(errno));
        return 2;
      }
      a->net.link.port.no_ifconfig = 1;
      a->net.link_open = 1;
      a->simu.sim_net = 1;
    } else if (!strcmp(argv[i], "--jog") && i + 2 < argc) {
      const char *jf = argv[++i];
      int ut = (int)strtol(argv[++i], 0, 0);
      int fd = open(jf, O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (fd < 0)
        perror(jf);
      else if (mdj_fd_forbidden(fd, jf)) {
        /* (never an MTD or memory device: mdj_devguard.h) */
        close(fd);
        fd = -1;
      }
      mdj_jog_attach(&a->ui.jog, fd, ut);
      a->inp.unit_type = ut;
      a->inp.npads = mdj_unit_pads(ut);
    } else if (!strcmp(argv[i], "--unit") && i + 1 < argc) {
      /* (the simulator as this unit: its buttons, its jog's display; its keymap further down, after the stick's
       * file) */
      a->inp.unit_type = (int)strtol(argv[++i], 0, 0);
      a->inp.npads = mdj_unit_pads(a->inp.unit_type);
      c->unit = 1;
      if (a->ui.jog.kind == MDJ_JOG_NONE)
        mdj_jog_attach(&a->ui.jog, -1, a->inp.unit_type);
    } else if (!strcmp(argv[i], "--link-serve") && i + 2 < argc) {
      const char *dir = argv[++i];
      int port = atoi(argv[++i]);
      if (!a->net.link_open) {
        mdj_link_open(&a->net.link, 0, (uint16_t)port, "/nonexistent", 0x51A1, "MDJ sim");
        a->net.link.port.no_ifconfig = 1;
        a->net.link_open = 1;
      }
      /* (the simulator: the other player's stick, served on the loopback) */
      if (mdj_link_serve_start(&a->net.link, dir) == 0) {
        mdj_link_serve_on(&a->net.link, 1);
        a->net.link_serving = 1;
        fprintf(stderr, "link: serving %s on tcp %d (sim)\n", dir, port);
      } else
        fprintf(stderr, "link: cannot serve %s on tcp %d\n", dir, port);
    } else if (!strcmp(argv[i], "--link-peer") && i + 1 < argc) {
      /* (the simulator: where paths that begin with /@link go) */
      int port = atoi(argv[++i]);
      a->lnk.peer_ip = 0x7f000001u;
      mdj_link_client_ip = a->lnk.peer_ip;
      mdj_link_client_port = (uint16_t)port;
      snprintf(a->lnk.peer_name, sizeof a->lnk.peer_name, "MDJ sim");
      a->simu.sim_link = 1;
      a->lnk.peer_seen_us = mdj_now_us();
    } else if (!strcmp(argv[i], "--audio") && i + 1 < argc) {
      /* (the sound's buffer for this run: app_audio_cli) */
      a->au.cli_rewind = -1;
      if (sscanf(argv[++i], "%d:%d:%d", &a->au.cli_period, &a->au.cli_periods, &a->au.cli_rewind) < 2) {
        fprintf(stderr, "--audio PERIOD:PERIODS[:REWIND]\n");
        return 2;
      }
      a->au.audio_cli = 1;
    } else {
      fprintf(stderr, "unknown arg %s\n", argv[i]);
      return 2;
    }
  }
  return 0;
}

/* what the state needs before anything runs, on the unit and in the simulator: the settings, the clock, the sync, the
 * hooks */
static void app_ready(app_t *a, const app_call_t *c) {
  a->cfg.settings_from_arg = c->settings != 0;
  if (c->settings)
    mdj_settings_load(&a->cfg.set, c->settings);
  app_apply_settings(a);
  app_clock_start(a);
  /* (our number comes with the claim: app_pl_net) */
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_OFF;
  a->simu.sp.mh = 0xff;
  a->net.bt.idx = INT64_MIN;
  mdj_fopen_hook = mdj_link_fopen_hook;
  a->dk.fader_q16 = 65536;
  /* the two hooks of app_link.h, set before any thread starts */
  a->proc.main_th = pthread_self();
  g_link_app = a;
  mdj_link_wait_hook = app_link_wait;
  mdj_mp3_stop_hook = app_mp3_stop;
  a->nav.lib_srt = a->lnk.rlib_srt = 0xff;
}

/* ---- the unit's start: its steps in their order, which counts (app_start) ---- */
/* who may end the process, the heartbeat, the hand-over's note */
static void app_start_process(app_t *a) {
  g_app = a;
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_term;
  sigaction(SIGTERM, &sa, 0);
  sigaction(SIGINT, &sa, 0);
  signal(SIGPIPE, SIG_IGN);
  signal(SIGHUP, SIG_IGN);
  const char *hb = getenv("MDJ_HEARTBEAT");
  if (hb && *hb) {
    snprintf(a->proc.hb_path, sizeof a->proc.hb_path, "%s", hb);
    a->proc.hb_last_us = mdj_now_us() - 2000000;
    app_heartbeat(a);
  }
  /* (the hand-over's note is never an MTD or memory device) */
  const char *ho = getenv("MDJ_HANDOVER");
  struct stat hs;
  if (ho && *ho) {
    if (stat(ho, &hs) == 0 && mdj_dev_forbidden(hs.st_mode, hs.st_rdev))
      fprintf(stderr, "MDJ_HANDOVER=%s: an MTD or memory device: no hand-over note\n", ho);
    else
      snprintf(a->proc.ho_path, sizeof a->proc.ho_path, "%s", ho);
  }
}

/* the control device, the crash handler and the mute come FIRST, before anything reads the stick. The stock app may
 * have been ended with its outputs live, and nobody vouches for what is on a stick: a crash while it is read mutes as
 * well, and so does a hand-over from there. /dev/keyb opens only once, so this is its one open, and the exit frees it
 * for the stock app */
static void app_start_control(app_t *a, const app_call_t *c) {
  /* (never an MTD or memory device) */
  mdj_out_open(&a->ui.out, c->keyb, c->vfd);
  mdj_out_guard(&a->ui.out, c->keyb, c->vfd);
  a->ui.have_out = a->ui.out.keyb_fd >= 0;
  /* (a crash from here on mutes first) */
  if (a->ui.have_out) {
    app_crash_install(&a->ui.out);
    mdj_out_ext_mute(&a->ui.out, 1);
  }
}

/* the console's blank timer of 600 s, still before the stick: a write to tty0 takes the console's semaphore, and a
 * blank that had begun would hold it. fb0 is opened first, and tty0 written only where that went well, so never on a
 * computer. Neither changes the panel. What does waits until it is clear that the unit is not handed back at once
 * (app_start_stick): a start with MDJ_STOCK on the stick, or a crash while the stick is read, leaves the panel to the
 * stock app as it was. 1: there is a framebuffer */
static int app_start_console(app_t *a, const app_call_t *c) {
  if (mdj_fb_open(&a->ui.fb, c->fbdev) != 0)
    return 0;
  fprintf(stderr, "console: %s\n",
          mdj_console_disarm(c->tty0) == 0
              ? "blank timer disarmed, cursor off (as the stock app's init lcd)"
              : "tty0 not written: the 600 s blank stays armed if the stock app never ran");
  return 1;
}

/* the stick; and with MDJ_STOCK on it the unit goes back at once, with the outputs muted */
MDJ_TAKES_DECK_LOCK
static void app_start_stick(app_t *a) {
  /* a run that crashed has left its mount behind. The stick would look present with no device to watch, and the stock
   * app would find it busy: so it is detached, and mounted anew */
  if (path_is_mountpoint(a->usb.stick) == 1) {
    fprintf(stderr, "usb: %s was still mounted (a previous run ended without unmounting): detached\n", a->usb.stick);
    umount2(a->usb.stick, MNT_DETACH);
  }
  if (app_mount_stick(a) < 0)
    fprintf(stderr, "no library on %s (yet)\n", a->usb.stick);
  if (a->proc.handover)
    app_shutdown(a, 42, a->proc.handover);
}

/* the screen, by the panel driver's two buffers or else by fb0; and what follows from the unit's type, which is asked
 * for only here, for the stick's MDJ_KEYMAP.txt comes before what the type has: the buttons, the lights, the jog's
 * display, and which way round the frames go */
MDJ_TAKES_DECK_LOCK
static void app_start_screen(app_t *a, const app_call_t *c, int fb_open) {
  if (fb_open)
    app_fb_two(a);
  a->ui.have_fb = fb_open;
  if (a->ui.have_out) {
    a->inp.unit_type = mdj_jog_query_unit(a->ui.out.keyb_fd);
    a->inp.npads = mdj_unit_pads(a->inp.unit_type);
    mdj_keymap_unit(&a->inp.km, a->inp.unit_type);
    mdj_led_unit(a->inp.unit_type);
    a->inp.km_unit = 1;
    mdj_jog_attach(&a->ui.jog, a->ui.out.vfd_fd, a->inp.unit_type);
    fprintf(stderr, "unit type 0x%x (%s) -> %d hot cue pads, jog display: %s\n", a->inp.unit_type,
            mdj_unit_name(a->inp.unit_type), a->inp.npads,
            a->ui.jog.kind == MDJ_JOG_HT1621    ? "HT1621 rings"
            : a->ui.jog.kind == MDJ_JOG_LEDRING ? "36-LED ring"
                                                : "none");
  }
  a->ui.fb_rot_on = 1;
  app_fb_rot(a, 1);
  if (!a->ui.have_out)
    fprintf(stderr, "%s: %s%s\n", c->keyb, strerror(a->ui.out.keyb_errno),
            a->ui.out.keyb_errno == EBUSY ? " (another program has it open: the stock app, or a second player)" : "");
  if (a->ui.out.vfd_fd < 0)
    fprintf(stderr, "%s: %s (jog display off)\n", c->vfd, strerror(a->ui.out.vfd_errno));
}

/* the sound comes up in the stock app's order: muted, above; the DAC's card, picked as that app picks it; the DAC
 * repaired right after the open; then the settle signal, on the audio thread */
static void app_start_sound(app_t *a, const app_call_t *c) {
  char dev[64], mir[64], why[160];
  mdj_alsa_pick(0, 0, dev, sizeof dev, mir, sizeof mir, why, sizeof why);
  const char *pcm = c->pcm ? c->pcm : dev;
  fprintf(stderr, "audio: %s -> %s%s\n", why, pcm, c->pcm2 ? " (--pcm)" : "");
  snprintf(g_pcm2, sizeof g_pcm2, "%s", c->pcm2 ? c->pcm2 : mir);
  if (!strcmp(g_pcm2, pcm))
    g_pcm2[0] = 0;
  if (mdj_alsa_ensure_node(pcm, 0) < 0)
    fprintf(stderr, "audio: %s does not exist and sysfs has no numbers for it\n", pcm);
  if (g_pcm2[0])
    mdj_alsa_ensure_node(g_pcm2, 0);
  /* the sound's buffer: by the settings of the stick, which has been mounted, or by --audio */
  if (a->au.audio_cli) {
    app_audio_cli(a);
    fprintf(stderr, "audio: --audio %d:%d:%d for this run (self-tuning off, nothing saved)\n", a->cfg.set.audio_period,
            a->cfg.set.audio_periods, a->cfg.set.audio_rewind);
  }
  snprintf(g_pcm, sizeof g_pcm, "%s", pcm);
  a->au.au_periods_want = 0;
  if (mdj_alsa_open(&g_alsa, pcm, 44100, (unsigned)a->cfg.set.audio_period, (unsigned)a->cfg.set.audio_periods) < 0) {
    fprintf(stderr, "audio device unavailable\n");
    return;
  }
  if (a->ui.have_out)
    mdj_out_dac_fix(&a->ui.out);
  const int tr = mdj_thread_start(&a->au.au_th, audio_thread, a);
  /* (no audio thread: 43 further down, as without a sound card) */
  if (tr) {
    a->au.au_thread_err = tr;
    fprintf(stderr, "audio: the audio thread could not start (%s)\n", strerror(tr));
  } else
    a->au.have_audio = 1;
}

/* the LINK port: our beacons, and with link_share the file service, which gives the other player our stick to read.
 * Nothing that lasts is touched (SAFETY D6) */
static void app_start_link(app_t *a) {
  unlink("/tmp/mdj_link_export.pdb"); /* a killed run's copy of the other player's library (RAM) */
  if (mdj_link_open(&a->net.link, MDJ_LINK_UDP, MDJ_LINK_TCP, "/sys/class/net", 0, 0) != 0) {
    fprintf(stderr, "link: no UDP socket (%s): BEAT SYNC off\n", strerror(errno));
    return;
  }
  /* (id 0: it comes from the port's MAC, and so stays the same from run to run. No beacon goes out before the port is
   * there) */
  a->net.link_open = 1;
  if (a->cfg.set.link_share) {
    if (mdj_link_serve_start(&a->net.link, a->usb.stick) == 0) {
      a->net.link_serving = 1;
      mdj_link_serve_on(&a->net.link, a->usb.stick_present);
    } else
      fprintf(stderr, "link: file service on tcp %d could not start: %s\n", MDJ_LINK_TCP, strerror(errno));
  }
  fprintf(stderr, "link: udp %d (beacons), file service %s\n", MDJ_LINK_UDP, a->net.link_serving ? "on" : "off");
}

/* a player that has no screen, no buttons or no sound must not sit there and look alive: 43 sends the checker on to the
 * next candidate, which for the player in the image is the stock app (SAFETY D2) */
MDJ_TAKES_DECK_LOCK
static void app_start_or_leave(app_t *a, const app_call_t *c) {
  if (a->ui.have_fb && a->ui.have_out && a->au.have_audio)
    return;
  char why[512], kb[320] = "";
  if (!a->ui.have_out)
    snprintf(kb, sizeof kb, " no control/input device (%s: %s)", c->keyb, strerror(a->ui.out.keyb_errno));
  snprintf(why, sizeof why, "cannot drive this hardware:%s%s%s", a->ui.have_fb ? "" : " no framebuffer", kb,
           a->au.have_audio      ? ""
           : a->au.au_thread_err ? " no audio thread"
                                 : " no audio device");
  app_shutdown(a, 43, why);
}

/* the 1 ms reader: from here on it alone reads /dev/keyb and writes its LED records, and the main loop acts on what it
 * posts (mdj_reader.h). Where its thread cannot start, the main loop reads once a pass, by the same step
 * (app_input_pass) */
MDJ_TAKES_DECK_LOCK
static void app_start_reader(app_t *a) {
  pthread_mutex_lock(&a->dk.mx);
  app_rd_settings(a);
  pthread_mutex_unlock(&a->dk.mx);
  int tr = mdj_thread_start(&a->inp.rd_th, app_reader, a);
  a->inp.rd_thread = tr == 0;
  if (tr)
    fprintf(stderr,
            "input: the 1 ms reader could not start (%s): the main loop reads /dev/keyb once a pass, as before\n",
            strerror(tr));
  else
    fprintf(
        stderr,
        "input: the 1 ms reader reads /dev/keyb every %d us while the jog is touched or turning (a count or a touch within %d ms), every %d us otherwise (DECISIONS Q160; SCHED_FIFO %d asked), the jog fed every %d us and at each touch change, the nudge every read\n",
        MDJ_RD_PERIOD_US, MDJ_RD_ACTIVE_US / 1000, MDJ_RD_SLOW_US, MDJ_RD_PRIO, MDJ_RD_FEED_US);
}

/* the unit's start. Gives back the descriptor that the passes read the buttons with */
MDJ_TAKES_DECK_LOCK
static int app_start(app_t *a, const app_call_t *c) {
  app_start_process(a);
  app_start_control(a, c);
  const int fb_open = app_start_console(a, c);
  app_start_stick(a);
  app_start_screen(a, c, fb_open);
  app_start_sound(a, c);
  app_start_link(a);
  /* every page of the player stays in RAM. The unit has no swap, so this costs nothing, and the audio thread never has
   * to wait for a page on a path that it takes for the first time. A refusal is logged, and the player goes on. (It
   * needs root: under a limit on locked memory the window's mapping, 10 MB, would fail later) */
  if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0)
    fprintf(stderr, "mlockall: %s (going on without)\n", strerror(errno));
  /* (the control device's own descriptor: the driver refuses a second open with EBUSY) */
  const int kfd = a->ui.have_out ? a->ui.out.keyb_fd : -1;
  /* MDJ_DIAG on the stick: its report comes before the player gives up, for that is what such a start needs, and before
   * the 1 ms reader, for it reads the device itself */
  app_diag(a, kfd);
  app_start_or_leave(a, c);
  if (c->mp3)
    app_load_files(a, c->mp3, c->dat, c->ext, 0);
  app_start_reader(a);
  return kfd;
}

/* Once the call has been read, a simulation goes its own way (app_simulate). On the unit come the start, and then one
 * pass after the other until somebody stops them: the end of the player is app_shutdown */
int main(int argc, char **argv) {
  /* (mdj_checker.sh tries a player from the stick: nothing is touched) */
  if (argc == 2 && !strcmp(argv[1], "--ping")) {
    puts("mdj_player ping ok");
    return 0;
  }
  app_t *a = app_new();
  app_call_t c;
  const int bad = app_call_read(a, argc, argv, &c);
  if (bad)
    return bad;
  app_ready(a, &c);
  if (a->simu.sim)
    return app_simulate(a, &c);
  app_loop_t l = {.kfd = app_start(a, &c)};
  l.last = a->ui.fb_log_us = mdj_now_us();
  while (MDJ_LOAD(a->au.run))
    app_unit_pass(a, &l);
  if (a->proc.handover)
    app_shutdown(a, 42, a->proc.handover);
  app_shutdown(a, 0, a->proc.term ? "SIGTERM/SIGINT: clean stop" : "main loop ended");
  return 0;
}

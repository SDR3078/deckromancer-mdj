/* jumprace_test — hot cues and RELOOP pressed on the panel while the deck plays, QUANTIZE on: the player's own 1 ms
 * reader, its own audio thread and its main loop at once (src/mdj_player.c included whole, its main renamed; release
 * A65, DECISIONS Q310, FINDINGS Addendum 107 §6). A socket pair stands in for /dev/keyb, a file for the sound device,
 * which takes the periods four times as fast as they sound and keeps what it was given.
 *
 * The track names its frames, so the sound itself says where the deck was. The beats are 21,000 frames each and nothing
 * but hot cues, RELOOP and the loop's repeats moves the deck: whatever it does, the place in the beat goes on from
 * frame to frame. One jump out of its beat, torn between two threads or made twice, breaks that.
 *
 * For ThreadSanitizer above all: what waits is written by the reader's thread and by the audio thread, and read by the
 * lights and the screen; the deck lock must hold all of it. And what the audio thread does around such a jump: the
 * queued sound stays (audio_rewind is on), and the output clock, by which our beats are sent, has the beat at its time.
 * usage: jumprace_test DIR prints a line a check, "PASSED: 0 failure(s)" and exit 0, or "FAILED: ..." and exit 1 */
#define _GNU_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sound/asound.h>
#include <time.h>
#include <unistd.h>
#include "common/mdj_thread.h"

/* ---- the sound device ---- */
#define PCM    "/jumprace_test/pcm"
#define FASTER 4
#define KEPT   (44100 * 40) /* output frames */
static char g_dir[400];
static int16_t g_out[KEPT * 2]; /* what it was given: the audio thread's until it has ended */
static uint32_t g_given;
static int g_taken_back; /* how often sound that was queued was taken back */
static int g_pcm_fd = -1;
static int64_t g_from_us;

static int64_t now_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void wait_us(long us) {
  struct timespec r = {us / 1000000, us % 1000000 * 1000};
  while (nanosleep(&r, &r) && errno == EINTR) {
  }
}

static int pcm_open(const char *path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  const mode_t mode = flags & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
  va_end(ap);
  if (strcmp(path, PCM))
    return open(path, flags, mode);
  char file[500];
  snprintf(file, sizeof file, "%s/jumprace.pcm", g_dir);
  g_pcm_fd = open(file, O_RDWR | O_CREAT | (flags & O_NONBLOCK), 0644);
  return g_pcm_fd;
}

static struct snd_interval *number(struct snd_pcm_hw_params *h, int k) {
  return &h->intervals[k - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static int64_t played(void) {
  return (now_us() - g_from_us) * 44100 / 1000000 * FASTER;
}

static int pcm_ioctl(int fd, unsigned long what, ...) {
  va_list ap;
  va_start(ap, what);
  void *arg = va_arg(ap, void *);
  va_end(ap);
  if (fd != g_pcm_fd)
    return ioctl(fd, what, arg);
  if (what == SNDRV_PCM_IOCTL_HW_PARAMS) {
    struct snd_pcm_hw_params *h = arg;
    const unsigned period = number(h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min,
                   periods = number(h, SNDRV_PCM_HW_PARAM_PERIODS)->min;
    number(h, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->max = period;
    number(h, SNDRV_PCM_HW_PARAM_PERIODS)->max = periods;
    number(h, SNDRV_PCM_HW_PARAM_RATE)->max = number(h, SNDRV_PCM_HW_PARAM_RATE)->min;
    number(h, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min = number(h, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->max = period * periods;
    return 0;
  }
  if (what == SNDRV_PCM_IOCTL_DELAY) {
    const int64_t left = g_given - played();
    *(snd_pcm_sframes_t *)arg = (snd_pcm_sframes_t)(left > 0 ? left : 0);
    return 0;
  }
  if (what == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
    struct snd_xferi *x = arg;
    if (!g_given)
      g_from_us = now_us();
    const uint32_t n = g_given + x->frames <= KEPT ? (uint32_t)x->frames : 0;
    memcpy(g_out + (size_t)g_given * 2, x->buf, (size_t)n * 4);
    g_given += n;
    x->result = (snd_pcm_sframes_t)x->frames;
    while (n && g_given - played() > 1280)
      wait_us(200);
    return 0;
  }
  if (what == SNDRV_PCM_IOCTL_REWIND)
    g_taken_back++;
  return 0; /* (it and the others: taken) */
}

static int not_asked(pthread_t t, int policy, const struct sched_param *p) {
  (void)t;
  (void)policy;
  (void)p;
  return 0;
}

static void acted(int key, int down);
#define open(...)                         pcm_open(__VA_ARGS__)
#define ioctl(...)                        pcm_ioctl(__VA_ARGS__)
#define pthread_setschedparam(t, p, s)    not_asked(t, p, s)
#define MDJ_ACT_HOOK(a, key, down, shift) acted(key, down)
#define main                              mdj_player_main
#include "mdj_player.c"
#include "only_tests.h"
#undef main
#undef open
#undef ioctl
#undef pthread_setschedparam
#include "check.h"

/* ---- the track, 40 s, and its beats ---- */
#define FRAMES (44100 * 40)
#define BEAT   21000u
static int16_t g_track[FRAMES * 2];
static mdj_beat_t g_beats[FRAMES / BEAT];

static void name_frames(void) {
  for (uint32_t f = 0; f < FRAMES; f++) {
    g_track[f * 2] = (int16_t)(4096 + (f & 8191));
    g_track[f * 2 + 1] = (int16_t)(4096 + (f >> 13));
  }
}

/* the frame that sounds, or -1: silence, or a name no frame has (in a soft edge) */
static int32_t named(const int16_t *o) {
  const int32_t low = o[0] - 4096, high = o[1] - 4096;
  if (low < 0 || low > 8191 || high < 0 || high > FRAMES >> 13)
    return -1;
  return high << 13 | low;
}

/* ---- the panel ---- */
static int g_sv[2], g_main_tid, g_by_reader, g_pressed, g_stop;
static app_t *g_a;

static void acted(int key, int down) {
  (void)key;
  /* (under the deck lock) */
  if (down && (int)syscall(SYS_gettid) != g_main_tid)
    g_by_reader++;
}

static void send_buttons(int key) {
  uint8_t r[MDJ_KEYB_REC];
  memset(r, 0, sizeof r);
  for (int b = 0; b < 3; b++) {
    const mdj_keymap_t *m = &g_a->inp.km;
    const uint32_t v = key >= 0 && m->bank[key] == b ? ((uint32_t)b << 16) | m->centre[key] : MDJ_LADDER_NONE;
    for (int i = 0; i < 4; i++)
      r[4 * b + i] = (uint8_t)(v >> (8 * i));
  }
  r[30] = r[32] = 1; /* (no EJECT, no SHIFT) */
  while (send(g_sv[1], r, sizeof r, 0) < 0 && (errno == EAGAIN || errno == EINTR))
    wait_us(500);
  uint8_t lights[64];
  while (recv(g_sv[1], lights, sizeof lights, MSG_DONTWAIT) > 0) {
  }
}

static void *fingers(void *arg) {
  static const int keys[8] = {K_HOT1, K_HOT2, K_HOT3, K_HOT4, K_RELOOP, K_HOT1, K_HOT2, K_RELOOP};
  uint32_t x = 1;
  (void)arg;
  while (!MDJ_LOAD(g_stop)) {
    x = x * 1664525u + 1013904223u;
    const int key = keys[x >> 29];
    send_buttons(key);
    g_pressed++;
    wait_us(12000 + (long)(x >> 8 & 0x7fff)); /* held for 12 to 45 ms */
    send_buttons(-1);
    wait_us(12000 + (long)(x >> 4 & 0xffff)); /* the next one 12 to 78 ms later: many before the last has come */
  }
  return 0;
}

static app_t *the_app(void) {
  app_t *a = calloc(1, sizeof *a);
  pthread_mutex_init(&a->dk.mx, 0);
  a->au.run = 1;
  a->dk.pitch_q16 = a->dk.fader_q16 = 65536;
  a->dk.ev_key = -1;
  a->ui.t0_us = mdj_now_us();
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_rd_init(&a->inp.rd);
  mdj_settings_defaults(&a->cfg.set);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  mdj_sync_init(&a->net.sync, 0);
  mdj_pl_init(&a->net.pl, "MDJ", a->cfg.set.player_number);
  a->net.pl_state_was = MDJ_PL_ST_OFF;
  a->net.bt.idx = INT64_MIN;
  a->inp.unit_type = 0x0d; /* an MDJ-900 */
  a->inp.npads = mdj_unit_pads(a->inp.unit_type);
  mdj_keymap_unit(&a->inp.km, a->inp.unit_type);
  mdj_led_unit(a->inp.unit_type);
  mdj_jog_attach(&a->ui.jog, -1, a->inp.unit_type);
  if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, g_sv))
    exit(2);
  for (int i = 0; i < 2; i++)
    fcntl(g_sv[i], F_SETFL, fcntl(g_sv[i], F_GETFL) | O_NONBLOCK);
  a->ui.out.keyb_fd = g_sv[0];
  a->ui.out.vfd_fd = -1;
  a->ui.out.usb = MDJ_USB_MSD;
  a->ui.out.dirty = a->ui.out.muted = 1;
  a->ui.have_out = 1;
  return a;
}

static mdj_deck_t *the_deck(void) {
  mdj_grid_t g = {0};
  g.b = g_beats;
  g.n = sizeof g_beats / sizeof *g_beats;
  for (uint32_t i = 0; i < g.n; i++)
    g_beats[i] = (mdj_beat_t){.frame = 1000 + i * BEAT, .bpm100 = 12600, .beat = (uint8_t)(i % 4 + 1)};
  mdj_deck_t *d = calloc(1, sizeof *d);
  mdj_deck_init(d, g_track, FRAMES, 44100, g);
  d->vinyl = 0;
  d->hot[0] = 1000 + 5 * BEAT;
  d->hot[1] = 1000 + 20 * BEAT + BEAT / 3; /* off the beat: its jump keeps the beat too */
  d->hot[2] = 1000 + 30 * BEAT;
  d->hot_out[2] = d->hot[2] + 2 * BEAT; /* a hot loop */
  d->hot[3] = 1000 + 11 * BEAT;
  d->loop_in = 1000 + 14 * BEAT;
  d->loop_out = d->loop_in + BEAT;
  mdj_deck_seek(d, 1000 + 8 * BEAT);
  d->clk.playing = 1;
  return d;
}

/* what sounded: how often it went on from another place, and how often off its beat */
static void listen_to(uint32_t n, int *jumps, int *off, uint32_t *unnamed) {
  int64_t phase = -1; /* the place in the beat of the frame that would have sounded at output frame 0 */
  int64_t was = -1;
  int run = 0;
  for (uint32_t i = 1; i < n; i++) {
    const int32_t f = named(g_out + (size_t)i * 2), before = named(g_out + (size_t)(i - 1) * 2);
    run = f >= 0 && f == before + 1 ? run + 1 : 0;
    *unnamed += phase >= 0 && !run; /* (before the first music the outputs ramp up) */
    /* (eight in a row: no name out of an edge by chance) */
    if (run != 8)
      continue;
    const int64_t from = (int64_t)f - i, here = ((from % (int64_t)BEAT) + BEAT) % BEAT;
    if (was >= 0 || phase >= 0) {
      *jumps += from != was;
      *off += here != phase;
    }
    was = from;
    phase = here;
  }
}

/* a period with a jump in it, for the output clock: our beats are sent by what it says is heard, and when */
static void two_pieces(void) {
  static int16_t o[256 * 2];
  int good = 0, jumps = 0;
  mdj_deck_t *d = the_deck();
  for (int k = 0; k < 8; k++) {
    mdj_deck_seek(d, 1000 + 8 * BEAT + (uint32_t)k * BEAT / 8);
    d->loop_active = 0;
    mdj_hot_press(d, k % 2, 0);
    for (int i = 0; i < 90 && d->jump.what; i++) {
      const uint32_t gen = d->jump_gen, h0 = mdj_deck_heard_pos(d);
      /* (what is left of the edge: a late press has it still to come) */
      const int64_t left = d->jump.left >> 32, edge = 44 - d->jump.down;
      const uint32_t at = (uint32_t)(left < edge ? edge : left);
      app_oc_piece_t pc[2];
      memset(pc, 0, sizeof pc);
      mdj_deck_render(d, o, 256);
      const int n = app_oc_period(d, h0, 256, d->jump_gen != gen, pc);
      if (d->jump_gen == gen) {
        good -= n != 1 || pc[0].h0 != h0 || pc[0].n != 256 || pc[0].sf != 65536;
        continue;
      }
      jumps++;
      good += n == 2 && pc[0].h0 == h0 && pc[0].n == at && pc[0].sf == 65536 &&
              pc[1].h0 == d->hot[k % 2] + d->jump.on && pc[1].n == 256 - at && pc[1].sf == 65536;
    }
    mdj_deck_render(d, o, 256);
    app_oc_piece_t pc[2];
    good -= d->jump.at != MDJ_NO_JUMP || app_oc_period(d, mdj_deck_heard_pos(d) - 256, 256, 0, pc) != 1;
  }
  CHECK(
      jumps == 8 && good == 8,
      "the output clock has a period with a jump in it in two pieces, the second from where it landed, and any other in one (%d of 8)",
      good);
  int back = 0;
  for (int k = 0; k < 8; k++) { /* the landing is not the beat it was timed for: SLIP's way back, and BEAT JUMP */
    const uint32_t start = 1000 + 8 * BEAT + (uint32_t)(k * 2 + 1) * BEAT / 16;
    mdj_deck_seek(d, start);
    d->loop_active = 0;
    uint32_t played = 0;
    if (k % 2)
      mdj_beat_jump(d, 4);
    else {
      mdj_slip_set(d, 1);
      mdj_hot_press(d, 0, 0);
      for (; played < 100 * 256; played += 256)
        mdj_deck_render(d, o, 256);
      mdj_hot_release(d, 0);
    }
    app_oc_piece_t pc[2] = {{0}};
    int n = 0;
    uint32_t h0 = 0;
    for (int i = 0; i < 90 && n != 2; i++, played += 256) {
      h0 = mdj_deck_heard_pos(d);
      mdj_deck_render(d, o, 256);
      n = app_oc_period(d, h0, 256, 0, pc);
    }
    const uint32_t track = start + played - 256 + d->jump.at + (k % 2 ? 4 * BEAT : 0);
    back += n == 2 && pc[0].h0 == h0 && pc[0].n == d->jump.at && pc[1].h0 == track && pc[1].n == 256 - d->jump.at;
    mdj_slip_set(d, 0);
  }
  CHECK(
      back == 8,
      "... SLIP's way back and BEAT JUMP too: from where the track is by then, and from four beats further on (%d of 8)",
      back);
  mdj_deck_free(d);
  free(d);
}

/* what the other players and the screen are told while a jump waits, as by a CDJ-2000NXS2: a loop runs from the key on,
 * RELOOP's or a stored one's; a hot cue changes nothing. The screen draws RELOOP's as running */
static void told_meanwhile(app_t *a) {
  /* RELOOP, the hot loop, a hot cue */
  static const struct {
    int hot, state, drawn;
  } keys[3] = {{-1, 4, 1}, {2, 4, 0}, {0, 3, 0}};

  int good = 0;
  a->trk.have_track = 1;
  for (int k = 0; k < 3; k++) {
    mdj_pl_status_t before, waits;
    mdj_deck_t *d = a->dk.deck = the_deck();
    mdj_deck_seek(d, 1000 + 8 * BEAT + BEAT / 4);
    pthread_mutex_lock(&a->dk.mx);
    app_pl_status_fill(a, &before);
    if (keys[k].hot < 0)
      mdj_reloop(d);
    else
      mdj_hot_press(d, keys[k].hot, 0);
    app_pl_status_fill(a, &waits);
    app_deck_snap(a->ui.deck_snap, d);
    good += mdj_jump_waits(d) && !d->loop_active && before.play_state == 3 && waits.play_state == keys[k].state &&
            a->ui.deck_snap->loop_active == keys[k].drawn;
    pthread_mutex_unlock(&a->dk.mx);
    mdj_deck_free(d);
    free(d);
  }
  a->dk.deck = 0;
  CHECK(
      good == 3,
      "while it waits: the status says a loop runs for RELOOP and a stored loop, and the screen draws RELOOP's; for a hot cue neither changes (%d of 3)",
      good);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: jumprace_test DIR\n");
    return 2;
  }
  snprintf(g_dir, sizeof g_dir, "%s", argv[1]);
  g_main_tid = (int)syscall(SYS_gettid);
  signal(SIGPIPE, SIG_IGN);
  name_frames();
  two_pieces();
  app_t *a = g_a = the_app();
  told_meanwhile(a);
  a->cfg.set.audio_rewind = 1;
  a->cfg.set.audio_periods = 5;
  snprintf(g_pcm, sizeof g_pcm, "%s", PCM);
  a->dk.deck = the_deck();
  if (mdj_alsa_open(&g_alsa, g_pcm, 44100, (unsigned)a->cfg.set.audio_period, (unsigned)a->cfg.set.audio_periods)) {
    CHECK(0, "the stand-in for the sound device does not open");
    return verdict();
  }
  pthread_t audio, reader, hand;
  if (pthread_create(&audio, 0, audio_thread, a) || pthread_create(&reader, 0, app_reader, a))
    return 1;
  a->au.have_audio = 1;
  a->inp.rd_th = reader;
  a->inp.rd_thread = 1;
  if (pthread_create(&hand, 0, fingers, 0))
    return 1;
  int64_t last = mdj_now_us();
  int shown = 0, lit = 0;
  for (const int64_t end = now_us() + 9000000; now_us() < end; wait_us(2000)) {
    /* the main loop: the keys left to it, the lights, the screen's copy of the deck */
    app_input_pass(a, g_sv[0], mdj_now_us(), &last);
    app_leds(a);
    pthread_mutex_lock(&a->dk.mx);
    app_deck_snap(a->ui.deck_snap, a->dk.deck);
    shown += mdj_jump_waits(a->ui.deck_snap);
    lit += mdj_reloop_waits(a->dk.deck) && !a->dk.deck->loop_active;
    pthread_mutex_unlock(&a->dk.mx);
  }
  MDJ_STORE(g_stop, 1);
  pthread_join(hand, 0);
  pthread_mutex_lock(&a->dk.mx);
  MDJ_STORE(a->inp.rd.stop, 1);
  const uint32_t made = a->dk.deck->jump_gen;
  const int playing = a->dk.deck->clk.playing;
  const uint32_t lead = a->dk.deck->lead;
  pthread_mutex_unlock(&a->dk.mx);
  pthread_join(reader, 0);
  MDJ_STORE(a->au.run, 0);
  pthread_join(audio, 0);
  int jumps = 0, off = 0;
  uint32_t unnamed = 0;
  listen_to(g_given, &jumps, &off, &unnamed);
  CHECK(
      g_pressed > 60 && g_by_reader >= g_pressed * 9 / 10 && playing,
      "hot cues and RELOOP on the panel, before and after the last one had come: the 1 ms reader acts on them, and the deck plays on");
  CHECK(shown > 100 && lit > 10, "the screen's copy and the lights see a jump that waits");
  CHECK(made > 40 && jumps >= (int)made / 2, "the jumps are in the sound");
  CHECK(!off, "the beat ran on through every one of them (%d did not)", off);
  CHECK(unnamed < 100 * (uint32_t)(jumps + 2), "and nothing but their soft edges is missing from the music");
  CHECK(!g_taken_back,
        "audio_rewind on: no queued sound was taken back for them, they are timed for the queue as it is (%d)",
        g_taken_back);
  CHECK(
      lead == 5 * 256 + 128,
      "the deck knows how long after its rendering a period is heard, the buffer's 5 periods and half a one (%u frames)",
      lead);
  fprintf(
      stderr,
      "jumprace: %d presses, %d by the reader, %u relocations, %d places the sound went on from, %u frames unnamed of %u\n",
      g_pressed, g_by_reader, made, jumps, unnamed, g_given);
  mdj_deck_free(a->dk.deck);
  free(a->dk.deck);
  free(a->ui.deck_snap);
  mdj_alsa_close(&g_alsa);
  char file[500];
  snprintf(file, sizeof file, "%s/jumprace.pcm", g_dir);
  remove(file);
  free(a);
  return verdict();
}

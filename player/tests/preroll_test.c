/* preroll_test — the cue pre-rolls of test player 6f (src/dj/mdj_pcm.h; Sander's decisions of 2026-12-01, DECISIONS
 * Q199's first item and Q203's second: "4 s of sound kept ready before each hot cue and the CUE point"; FINDINGS
 * Addendum 85) and the VINYL lights' readiness. No hardware, no real track: a WAV source the test writes (16-bit mono,
 * frame f's sample pat(f), so every frame can be checked) and the synthetic MP3 of tests/testdata; the real window (60
 * s, 20 s kept behind) and fill step; the decoder's seeks and decoded frames counted. Each check fails without its
 * change.
 *   [1] the sizes, as mdj_pcm_init sets them: the part before a point 4 s at 44.1 and 48 kHz, capped in bytes above (48
 *       kHz's 4 s, 192,000 frames: 2 s at 96 kHz, 1 s at 192 kHz); the pre-roll (the memory cues' part from the point
 *       on) as before (24,000, 26,122, 52,244 and 104,489 frames); since test player 6f2 (DECISIONS Q217) the part from
 *       the CUE point and a hot cue on longer at 44.1 and 48 kHz: since DECISIONS Q218 1 s (44,100 and 48,000 frames; 2
 *       s, 88,200 and 96,000, as 6f2 was first built), the pre-roll's above (Q144); the VINYL lights' 12 s, at most the
 *       behind margin (10 s at 96 kHz, 5 s at 192 kHz)
 *   [2] a far jump onto a hot cue whose pre-roll is whole: one step that copies it (no seek, nothing decoded), the
 *       window then exactly [point - 8 - 4 s, point - 8 + 1 s) (since DECISIONS Q218; 2 s as test player 6f2 was first
 *       built, 0.544 s before it), every frame the source's; the next steps in the fill order of any far jump (forwards
 *       to 2 s ahead first); the same on an MP3 (ten copies of tests/testdata/synth_caseA.mp3 end to end, 2 minutes),
 *       the copied frames those a straight decode of the file gives (what the window decodes)
 *   [3] onto a point whose part before it is not whole yet (just set, the decoder busy since): the re-centre as before
 *       (a seek, a decode)
 *   [4] a point moved: its slot invalid at once, then no copy at its old place nor at its new one until rebuilt;
 *       rebuilt, a copy at the new one and the frames the source's
 *   [5] a point moved while its pre-roll is built (between its decode and its publish: the main loop preempting the
 *       decoder): not published (the compare-and-swap of the slot's state); built again for the new point, the frames
 *       the source's (a plain store published the old frames under the new point)
 *   [6] a changed cue rebuilds only its own pre-roll: nine points whole; one hot cue moved: the other eight slots'
 *       state words, starts and before parts untouched, until whole again one part from the point on and one part
 *       before it decoded; a hot cue deleted: its slot holds none, its part before it freed at the next idle step; the
 *       CUE point on a hot cue: one slot for both
 *   [7] the memory cues: their part from the point on only (nothing kept before them), as before
 *   [8] mdj_pcm_backspin_ready (the VINYL lights blink until it says so): 12 s decoded behind the playhead at 44.1 kHz
 *       (11.99 s not, 12 s yes), the whole behind margin at 192 kHz (5 s); the window reaching the track's start, or
 *       the active loop's in-point; not with a re-centre pending or the playhead outside the window
 *   [9] (test player 6f's check, M2) a before part that cannot be kept: a stretch 2 s before a hot cue that decodes 100
 *       frames short (the source's decode wrapped: an MP3 frame libmad cannot decode, a corrupt FLAC frame), or no
 *       memory for the part (the allocator wrapped to refuse its size): the decoder goes idle (it started the part
 *       again at every idle step, for ever), the point marked none kept (nothing held, its buffer freed), counted once;
 *       a jump onto it re-centres as before; a deleted cue's part freed at the next idle step; the point moved (or
 *       memory there again): built whole; and a hot cue moved to the track's very start (nothing before it to keep):
 *       the 4 s it kept before its old point freed at the next idle step
 *   [10] (its low 5) the two write orders a reader relies on, looked at in every state between the writer's stores (the
 *        window's barrier,
 *       MDJ_PCM_BARRIER, a hook here): the copy at a far jump empties the window before it moves its base, so the audio
 *       thread never sees frames that are not the source's at their places; the main loop writes a slot's new point
 *       before its state's new generation, so a decoder that reads the state, then the point, never finds the final
 *       generation beside a point other than the final one
 *   [11] (test player 6f2; DECISIONS Q217) the part kept from the CUE point and each hot cue, 1 s since DECISIONS Q218
 *        (2 s as 6f2 was first
 *       built): built 1 s long at 44.1 kHz, the memory cues' 0.544 s, at 96 kHz 0.544 s (the part copied at a far jump:
 *       [point - 8 - 2 s, point - 8 + 0.544 s)); a memory cue named as a hot cue too (one slot): invalid at once and
 *       built again 1 s long, the memory cue back alone: built again 0.544 s long, its buffer the pre-roll's size
 *       again; a hot cue deleted: its slot's buffer the pre-roll's size at the next idle step; hot cues moved about
 *       many times: never more 1 s buffers than points that need them; no memory for a 1 s buffer: the pre-roll's 0.544
 *       s, as before
 *   [12] (release A60's review, its low L1; its harness work/rel60/review/demo/sc made deterministic) the main loop's
 *        cue changes with the decoder
 *       run after any one of mdj_pcm_set_cues's stores (MDJ_PCM_SET_HOOK, as a preemption of the main loop there would
 *       run it): a hot cue made a memory cue, and a memory cue made a hot cue, while a second point is still built, the
 *       decoder run until it idles after each store in turn; and 24 random changes of lists of one to four points over
 *       six, one step or until idle after each store: once idle every slot as its point needs (its kind's part from the
 *       point on, the source's frames, the parts before whole, a 1 s buffer for each CUE point and hot cue and no
 *       other). Stored after the slot's invalidation, a point's kind (cue_bw) was read old by a build in between: the
 *       part at the old size, published for good
 *   [13] (its low L2) the window's word of the audio thread's SCHED_FIFO (rt: src/mdj_player.c's dec_thread gives it
 *        g_au_fifo) not 1, not
 *       asked yet or refused: the CUE point's and the hot cues' parts the pre-roll's 0.544 s, a memory cue made a hot
 *       cue keeps its buffer, hot cues moved 20 times and all deleted: no buffer of a cue slot freed (free counted), no
 *       1 s buffer; granted: 1 s, resized as before
 * Host, ASan+UBSan (leak checks), 32-bit and ARMv5 (verify.sh), the same output. usage: preroll_test DIR TESTDATA (DIR:
 * where the WAV and the MP3 go, about 13 MB; TESTDATA: tests/testdata, for synth_caseA.mp3) */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "dj/mdj_src.h"
static uint64_t n_seek, n_frames;
/* [9]: decodes that touch [g_bad0, g_bad1) come 100 frames short */
static uint32_t g_bad0, g_bad1;
static uint64_t n_short;

static inline int pt_seek(mdj_src_t *s, int64_t pcm) {
  n_seek++;
  return mdj_src_seek(s, pcm);
}

static inline uint32_t pt_decode(mdj_src_t *s, int16_t *o, uint32_t mx) {
  int64_t p0 = s->pos;
  uint32_t n = mdj_src_decode(s, o, mx);
  if (g_bad1 && p0 < (int64_t)g_bad1 && p0 + n > g_bad0 && n > 100) {
    n -= 100;
    n_short++;
  }
  n_frames += n;
  return n;
}

/* [9]: the allocator refuses that size (no memory for a before part) */
static size_t g_refuse;
static uint64_t n_refused;

static void *pt_malloc(size_t n) {
  if (g_refuse && n == g_refuse) {
    n_refused++;
    return 0;
  }
  return malloc(n);
}

static void pt_barrier(void);  /* [10]: the states between the writers' stores */
static void pt_set_hook(void); /* [12]: the decoder run after one of mdj_pcm_set_cues's stores */
/* [13]: frees of a buffer one of free_w's cue slots holds (the audio thread reads those) */
struct mdj_pcm;
static struct mdj_pcm *free_w;
static uint64_t n_cue_freed;
static void pt_free(void *x);
#define mdj_src_seek        pt_seek
#define mdj_src_decode      pt_decode
#define MDJ_PCM_BARRIER()   pt_barrier()
#define MDJ_PCM_SET_HOOK(p) pt_set_hook()
static void pt_hook(struct mdj_pcm *p, int i);
#define MDJ_PCM_PUBLISH_HOOK(p, i) pt_hook((struct mdj_pcm *)(p), (i))
#define malloc                     pt_malloc
#define free                       pt_free
#include "dj/mdj_pcm.h"
#undef malloc
#undef free

static void pt_free(void *x) {
  mdj_pcm_t *w = (mdj_pcm_t *)free_w;
  if (w && x)
    for (int i = 0; i < MDJ_PCM_NCUE; i++)
      if (x == (void *)w->cue[i].buf)
        n_cue_freed++;
  free(x);
}

#include "dj/mdj_deck.h"
#include "wav_make.h"
#include "check.h"
#define R 44100u

/* the hook: once armed, the main loop moves the point being published (set_cues with the list given) */
static int hook_armed;
static uint32_t hook_list[MDJ_PCM_SHADOW_SLOT];
static int hook_n, hook_nb, hook_fired;

static void pt_hook(struct mdj_pcm *pp, int i) {
  (void)i;
  if (!hook_armed)
    return;
  hook_armed = 0;
  hook_fired++;
  mdj_pcm_set_cues((mdj_pcm_t *)pp, hook_list, hook_n, hook_nb);
}

/* [10]: armed, the hook looks at the window or the slots at each barrier: bar_win, the window [base, base+len) holds
 * the source's frames at their places (every 61st frame and the last); bar_cues, each slot's state word and point
 * recorded (64 states at most) */
static mdj_pcm_t *bar_w;
static int bar_win, bar_cues, bar_n, bar_bad;
static int bar_v[64][MDJ_PCM_NCUE];
static uint32_t bar_pt[64][MDJ_PCM_NCUE];

static void pt_barrier(void) {
  __asm__ __volatile__("" ::: "memory");
  mdj_pcm_t *w = bar_w;
  if (!w)
    return;
  if (bar_win) {
    uint32_t b = w->base, l = w->len;
    int ok = 1;
    for (uint32_t k = 0; k < l && ok; k += 61) {
      const int16_t *x = w->ring + (size_t)((b + k) % w->cap) * 2;
      ok = x[0] == pat(b + k) && x[1] == pat(b + k);
    }
    if (ok && l) {
      const int16_t *x = w->ring + (size_t)((b + l - 1) % w->cap) * 2;
      ok = x[0] == pat(b + l - 1) && x[1] == pat(b + l - 1);
    }
    if (!ok)
      bar_bad++;
  }
  if (bar_cues && bar_n < 64) {
    for (int i = 0; i < MDJ_PCM_NCUE; i++) {
      bar_v[bar_n][i] = w->cue[i].valid;
      bar_pt[bar_n][i] = w->cue_pt[i];
    }
    bar_n++;
  }
}

/* [12]: armed (set_at >= 0), the hook runs the decoder on set_w at the set_at-th of mdj_pcm_set_cues's stores (from 0;
 * set_n counts them), as a preemption of the main loop there would: set_steps steps, or until it idles (0); set_at
 * INT32_MAX: the stores only counted */
static mdj_pcm_t *set_w;
static int set_at = -1, set_n, set_steps;

static void pt_set_hook(void) {
  if (set_at < 0)
    return;
  if (set_n++ != set_at)
    return;
  for (int k = 0; k < 400000; k++)
    if (!mdj_pcm_fill_step(set_w) || (set_steps && k + 1 >= set_steps))
      break;
}

static int buf_is_src(const int16_t *b, uint32_t f0, uint32_t n) {
  for (uint32_t i = 0; i < n; i++) {
    int16_t v = pat(f0 + i);
    if (b[i * 2] != v || b[i * 2 + 1] != v)
      return 0;
  }
  return 1;
}

static char g_path[600], g_mp3[600];

static int open_win(const char *path, mdj_src_t *s, mdj_pcm_t *w) {
  if (mdj_src_open(s, path, MDJ_MP3_TRIM_NONE))
    return -1;
  if (mdj_pcm_init(w, s, 60, 20)) {
    mdj_src_close(s);
    return -1;
  }
  return 0;
}

static void close_win(mdj_src_t *s, mdj_pcm_t *w) {
  mdj_pcm_free(w);
  mdj_src_close(s);
}

static int slot_of(const mdj_pcm_t *w, uint32_t point) {
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++)
    if (w->cue_prio[i] >= 0 && w->cue_pt[i] == (point > 8 ? point - 8 : 0))
      return i;
  return -1;
}

static int whole(const mdj_pcm_t *w, int i) {
  if (i < 0)
    return 0;
  uint32_t s = w->cue_pt[i];
  uint32_t lo = s > w->before ? s - w->before : 0;
  return (w->cue[i].valid & 1) && w->cue[i].start == s && w->aft_at[i] == s && w->bef[i].at == s &&
         w->bef[i].start == lo && w->bef[i].len == s - lo;
}

/* steps until the decoder idles */
static int run_idle(mdj_pcm_t *w, int max) {
  int k = 0;
  for (; k < max && mdj_pcm_fill_step(w); k++) {
  }
  return k;
}

/* the window at `at`, playing parked there: decoded until the decoder idles (the window, then the pre-rolls) */
static void settle_at(mdj_pcm_t *w, uint32_t at) {
  w->want = at;
  w->seek_req = 1;
  run_idle(w, 400000);
}

/* [12]: a cue list (the CUE point and the hot cues first, nb of them; then the memory cues), and the slots as it needs
 * them once the decoder idles: each point (a point named twice one) in a slot of its own, built for it and published,
 * its part from the point on as long as its kind's (the CUE point's and a hot cue's 1 s, a memory cue's 0.544 s) and
 * the source's frames, the CUE point's and a hot cue's part before it whole; no other slot holding a point; a 1 s
 * buffer for each point that needs one and no other (the review's harness, work/rel60/review/demo/sc, its check) */
typedef struct {
  uint32_t f[4];
  int n, nb;
} cl_t;

static int cues_as_listed(const mdj_pcm_t *w, const cl_t *l) {
  int pts = 0, nbw = 0;
  for (int k = 0; k < l->n; k++) {
    int dup = 0, bw = k < l->nb;
    for (int j = 0; j < l->n; j++)
      if (l->f[j] == l->f[k]) {
        if (j < k)
          dup = 1;
        if (j < l->nb)
          bw = 1;
      }
    if (dup)
      continue;
    pts++;
    nbw += bw;
    int i = slot_of(w, l->f[k]);
    uint32_t s = l->f[k] > 8 ? l->f[k] - 8 : 0, want = bw ? w->after : w->preroll;
    if (i < 0 || !(w->cue[i].valid & 1) || w->cue[i].start != s || w->cue[i].len != want || w->cue_bw[i] != bw ||
        (bw && !whole(w, i)))
      return 0;
    for (uint32_t x = 0; x < want; x += 97) {
      int16_t v = pat(s + x);
      if (w->cue[i].buf[x * 2] != v || w->cue[i].buf[x * 2 + 1] != v)
        return 0;
    }
  }
  int held = 0, big = 0;
  for (int i = 0; i < MDJ_PCM_SHADOW_SLOT; i++) {
    held += w->cue_prio[i] >= 0;
    big += w->aft_cap[i] != 0;
  }
  return held == pts && big == nbw;
}

/* one run from no cue point (every slot holding none, the decoder idle): list a built; list b set and the decoder `pre`
 * steps into its work; list c set with the decoder run `steps` steps (0: until it idles) after its main loop's at-th
 * store (INT32_MAX: none, the stores counted into *stores); the decoder then until it idles: whether the slots are as c
 * needs them */
static int cue_run(mdj_pcm_t *w, const cl_t *a, const cl_t *b, int pre, const cl_t *c, int at, int steps, int *stores) {
  mdj_pcm_set_cues(w, 0, 0, 0);
  run_idle(w, 400000);
  mdj_pcm_set_cues(w, a->f, a->n, a->nb);
  run_idle(w, 400000);
  mdj_pcm_set_cues(w, b->f, b->n, b->nb);
  for (int k = 0; k < pre; k++)
    mdj_pcm_fill_step(w);
  set_w = w;
  set_n = 0;
  set_steps = steps;
  set_at = at;
  mdj_pcm_set_cues(w, c->f, c->n, c->nb);
  set_at = -1;
  if (stores)
    *stores = set_n;
  run_idle(w, 400000);
  return cues_as_listed(w, c);
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: preroll_test DIR TESTDATA\n");
    return 2;
  }
  setvbuf(stdout, 0, _IOLBF, 0);
  snprintf(g_path, sizeof g_path, "%s/pr_44100.wav", argv[1]);
  snprintf(g_mp3, sizeof g_mp3, "%s/pr_long.mp3", argv[1]);
  if (wav_write(g_path, R, 120 * R, pat)) {
    printf("cannot write %s\n", g_path);
    return 2;
  }
  {
    /* the MP3: ten copies end to end */
    char src[600];
    snprintf(src, sizeof src, "%s/synth_caseA.mp3", argv[2]);
    FILE *i = fopen(src, "rb"), *o = fopen(g_mp3, "wb");
    long n = 0;
    uint8_t *b = 0;
    if (i) {
      fseek(i, 0, SEEK_END);
      n = ftell(i);
      fseek(i, 0, SEEK_SET);
      b = malloc(n > 0 ? (size_t)n : 1);
      if (b && fread(b, 1, (size_t)n, i) != (size_t)n)
        n = 0;
      fclose(i);
    }
    if (o && b && n > 0)
      for (int k = 0; k < 10; k++)
        fwrite(b, 1, (size_t)n, o);
    free(b);
    if (!o || fclose(o) || n <= 0) {
      printf("cannot write %s\n", g_mp3);
      return 2;
    }
  }

  printf("[1] the sizes (mdj_pcm_init; the before part capped in bytes at 48 kHz's 4 s)\n");
  {
    static const uint32_t RT[4] = {44100, 48000, 96000, 192000}, BEF[4] = {176400, 192000, 192000, 192000},
                          PRE[4] = {24000, 26122, 52244, 104489}, AFT[4] = {44100, 48000, 52244, 104489},
                          RDY[4] = {529200, 576000, 960000, 960000};
    int ok = 1;
    char got[600];
    int gl = 0;
    for (int k = 0; k < 4; k++) {
      mdj_src_t s;
      memset(&s, 0, sizeof s);
      s.rate = RT[k];
      s.total = (int64_t)RT[k] * 300;
      mdj_pcm_t w;
      if (mdj_pcm_init(&w, &s, 60, 20)) {
        ok = 0;
        continue;
      }
      if (w.before != BEF[k] || w.preroll != PRE[k] || w.after != AFT[k] || w.ready_behind != RDY[k])
        ok = 0;
      gl += snprintf(got + gl, sizeof got - (size_t)gl,
                     "%s%u Hz: %.2f s before (%u B), %u from the point on (%u from a hot cue), ready at %.1f s behind",
                     k ? "; " : "", RT[k], (double)w.before / RT[k], w.before * 4, w.preroll, w.after,
                     (double)w.ready_behind / RT[k]);
      mdj_pcm_free(&w);
    }
    CHECK(ok, "%s", got);
  }

  printf("[2] a far jump onto a hot cue whose pre-roll is whole\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t A = 80 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    settle_at(&w, 10 * R);
    int i = slot_of(&w, A);
    int built = whole(&w, i) && buf_is_src(w.bef[i].buf, w.bef[i].start, w.bef[i].len) &&
                buf_is_src(w.cue[i].buf, w.cue[i].start, w.cue[i].len);
    uint64_t s0 = n_seek, f0 = n_frames;
    uint32_t c0 = w.copies;
    w.want = A;
    w.seek_req = 1;
    int n = mdj_pcm_fill_step(&w);
    uint32_t lo = A - 8 - w.before, hi = A - 8 + w.after;
    int copy = n > 0 && w.kind == MDJ_PCM_K_COPY && n_seek == s0 && n_frames == f0 && w.copies == c0 + 1 &&
               w.base == lo && w.base + w.len == hi && !w.seek_req && win_is_src(&w);
    int k1 = mdj_pcm_fill_step(&w), d1 = w.kind;
    uint32_t top1 = w.base + w.len;
    CHECK(
        built && copy && k1 > 0 && d1 == MDJ_PCM_K_FWD && top1 > hi && w.base == lo && win_is_src(&w),
        "the hot cue at 80 s, its pre-roll built while the window stood at 10 s: one step copies it, no seek, nothing decoded, the window [%.4f, %.4f) s (the point less 8 frames and 4 s, to the point less 8 and 1 s since Q218: 2 s as 6f2 was first built, 0.544 s before it), every frame the source's; the next step decodes forward (%d)",
        (double)w.base / R, (double)hi / R, d1);
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    int ok = 0;
    uint32_t A = 0, N = 0;
    char why[80] = "";
    if (!open_win(g_mp3, &s, &w)) {
      uint32_t T = (uint32_t)s.total;
      /* the hot cue far from the window at 10 s */
      A = T * 2 / 3;
      N = T;
      /* a straight decode of the whole file */
      int16_t *ref = (int16_t *)malloc((size_t)T * 4);
      uint32_t got = 0;
      if (ref) {
        mdj_src_t r;
        if (!mdj_src_open(&r, g_mp3, MDJ_MP3_TRIM_NONE)) {
          while (got < T) {
            uint32_t k = mdj_src_decode(&r, ref + (size_t)got * 2, T - got > 4096 ? 4096 : T - got);
            if (!k)
              break;
            got += k;
          }
          mdj_src_close(&r);
        }
      }
      mdj_pcm_set_cues(&w, &A, 1, 1);
      settle_at(&w, 10 * R);
      int i = slot_of(&w, A);
      uint64_t s0 = n_seek;
      w.want = A;
      w.seek_req = 1;
      int n = mdj_pcm_fill_step(&w);
      int same = ref && got == T && n > 0 && w.kind == MDJ_PCM_K_COPY && n_seek == s0 && whole(&w, i) &&
                 w.base == A - 8 - w.before;
      for (uint32_t f = w.base; same && f < w.base + w.len; f++) {
        const int16_t *x = mdj_pcm_frame(&w, f);
        if (x[0] != ref[f * 2] || x[1] != ref[f * 2 + 1]) {
          same = 0;
          snprintf(why, sizeof why, " (frame %u differs)", f);
        }
      }
      ok = same;
      free(ref);
      close_win(&s, &w);
    }
    CHECK(
        ok,
        "the same on an MP3 (%.2f s, the hot cue at %.2f s, the window at 10 s): one step, no seek, the copied window [%.2f, %.2f) s holds exactly the frames a straight decode of the file gives, as the window decodes them%s",
        (double)N / R, (double)A / R, (double)(A - 8 - 176400) / R, (double)(A - 8 + 44100) / R, why);
  }

  printf("[3] onto a point whose part before it is not whole yet\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    settle_at(&w, 10 * R);
    uint32_t A = 80 * R;
    /* set, and a few idle steps: its part from the point on, a piece before it */
    mdj_pcm_set_cues(&w, &A, 1, 1);
    for (int k = 0; k < 3; k++)
      mdj_pcm_fill_step(&w);
    int i = slot_of(&w, A);
    int part = (w.cue[i].valid & 1) && w.bef[i].len < w.before;
    uint64_t s0 = n_seek, f0 = n_frames;
    w.want = A;
    w.seek_req = 1;
    int n = mdj_pcm_fill_step(&w);
    CHECK(
        part && n > 0 && w.kind == MDJ_PCM_K_RECENTRE && n_seek > s0 && n_frames > f0 && w.base == A - 8 &&
            win_is_src(&w),
        "the hot cue just set, its part before it %.2f of 4 s: the re-centre as before (a seek, %llu frames decoded, the window from the point less 8 frames)",
        (double)w.bef[i].len / R, (unsigned long long)(n_frames - f0));
    close_win(&s, &w);
  }

  printf("[4] a point moved\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t A = 80 * R, B = 95 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    settle_at(&w, 10 * R);
    int i = slot_of(&w, A);
    int was = whole(&w, i);
    mdj_pcm_set_cues(&w, &B, 1, 1);
    int j = slot_of(&w, B);
    int inv = j == i && !(w.cue[j].valid & 1) && slot_of(&w, A) < 0;
    /* at its old place: no copy */
    uint64_t s0 = n_seek;
    w.want = A;
    w.seek_req = 1;
    mdj_pcm_fill_step(&w);
    int old_no = w.kind == MDJ_PCM_K_RECENTRE && n_seek > s0;
    settle_at(&w, 10 * R);
    int rebuilt = whole(&w, j) && buf_is_src(w.bef[j].buf, w.bef[j].start, w.bef[j].len);
    s0 = n_seek;
    w.want = B;
    w.seek_req = 1;
    mdj_pcm_fill_step(&w);
    int new_copy = w.kind == MDJ_PCM_K_COPY && n_seek == s0 && w.base == B - 8 - w.before && win_is_src(&w);
    CHECK(
        was && inv && old_no && rebuilt && new_copy,
        "the hot cue moved from 80 to 95 s: its slot invalid at once (the same slot, the old point gone); a jump to 80 s re-centres (no copy); rebuilt, a jump to 95 s copies the new pre-roll, the frames the source's");
    /* moved, and the jump before the rebuild */
    mdj_pcm_set_cues(&w, &A, 1, 1);
    s0 = n_seek;
    w.want = A;
    w.seek_req = 1;
    mdj_pcm_fill_step(&w);
    CHECK(
        w.kind == MDJ_PCM_K_RECENTRE && n_seek > s0 && win_is_src(&w),
        "moved back to 80 s and jumped to at once, before the rebuild: the re-centre (no copy of the slot's old frames)");
    close_win(&s, &w);
  }

  printf("[5] a point moved while its pre-roll is built (between its decode and its publish)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    settle_at(&w, 10 * R);
    uint32_t A = 80 * R, B = 97 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    hook_list[0] = B;
    hook_n = 1;
    hook_nb = 1;
    hook_fired = 0;
    hook_armed = 1;
    /* the build of A's part from the point on, B set meanwhile */
    mdj_pcm_fill_step(&w);
    int i = slot_of(&w, B);
    int unpub = hook_fired == 1 && i >= 0 && !(w.cue[i].valid & 1) && w.cue_pt[i] == B - 8;
    /* the audio thread finds nothing there */
    int seen = 0;
    for (uint32_t f = A; f < A + 1000; f += 7) {
      const int16_t *x;
      if (mdj_pcm_cue_taps(&w, f, &x))
        seen = 1;
    }
    settle_at(&w, 10 * R);
    int rebuilt = whole(&w, i) && w.cue[i].start == B - 8 && buf_is_src(w.cue[i].buf, w.cue[i].start, w.cue[i].len) &&
                  buf_is_src(w.bef[i].buf, w.bef[i].start, w.bef[i].len);
    CHECK(
        unpub && !seen && rebuilt,
        "the hot cue moved from 80 to 97 s just before the decoder published 80 s's part from the point on: not published (the slot's state moved on), no pre-roll at 80 s for the audio thread; built again for 97 s, the frames the source's");
    close_win(&s, &w);
  }

  printf("[6] a changed cue rebuilds only its own pre-roll\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P[9] = {5 * R, 20 * R, 30 * R, 45 * R, 60 * R, 70 * R, 85 * R, 95 * R, 105 * R};
    mdj_pcm_set_cues(&w, P, 9, 9);
    settle_at(&w, 10 * R);
    int all = 1;
    for (int k = 0; k < 9; k++)
      if (!whole(&w, slot_of(&w, P[k])))
        all = 0;
    int sv[MDJ_PCM_SHADOW_SLOT];
    uint32_t ss[MDJ_PCM_SHADOW_SLOT], bs[MDJ_PCM_SHADOW_SLOT];
    int16_t *bb[MDJ_PCM_SHADOW_SLOT];
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
      sv[k] = w.cue[k].valid;
      ss[k] = w.cue[k].start;
      bs[k] = w.bef[k].start;
      bb[k] = w.bef[k].buf;
    }
    int moved = slot_of(&w, P[4]);
    P[4] = 62 * R;
    mdj_pcm_set_cues(&w, P, 9, 9);
    int others = 1;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
      if (k == moved)
        continue;
      if (w.cue[k].valid != sv[k] || w.cue[k].start != ss[k] || w.bef[k].start != bs[k] || w.bef[k].buf != bb[k])
        others = 0;
    }
    uint64_t f0 = n_frames;
    int steps = 0;
    for (; steps < 400000 && mdj_pcm_fill_step(&w); steps++) {
    }
    uint64_t dec = n_frames - f0;
    int again = whole(&w, moved) && w.cue_pt[moved] == 62 * R - 8 &&
                buf_is_src(w.bef[moved].buf, w.bef[moved].start, w.bef[moved].len);
    int still = 1;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
      if (k == moved)
        continue;
      if (w.cue[k].valid != sv[k] || w.cue[k].start != ss[k])
        still = 0;
    }
    CHECK(
        all && others && again && still && dec == (uint64_t)w.after + w.before,
        "nine points whole; the hot cue at 60 s moved to 62 s: the other eight slots' state words, starts and parts before them untouched; whole again after %d steps that decoded %llu frames: its part from the point on (1 s since Q218) and its 4 s before it (%u + %u), nothing else",
        steps, (unsigned long long)dec, w.after, w.before);
    int del = slot_of(&w, P[8]);
    uint32_t Q[8];
    memcpy(Q, P, sizeof Q);
    mdj_pcm_set_cues(&w, Q, 8, 8);
    int gone = w.cue_prio[del] < 0 && !(w.cue[del].valid & 1) && w.bef[del].buf;
    run_idle(&w, 100);
    int freed = !w.bef[del].buf && !w.bef[del].cap;
    uint32_t C[3] = {30 * R, 30 * R, 45 * R};
    mdj_pcm_set_cues(&w, C, 3, 3);
    int used = 0;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++)
      if (w.cue_prio[k] >= 0)
        used++;
    run_idle(&w, 400000);
    int nbef = 0;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++)
      if (w.bef[k].buf)
        nbef++;
    CHECK(
        gone && freed && used == 2 && nbef == 2 && whole(&w, slot_of(&w, 30 * R)) && whole(&w, slot_of(&w, 45 * R)),
        "the hot cue at 105 s deleted: its slot holds none at once, its part before it freed at the next idle step; the CUE point on the hot cue at 30 s: one slot for both (%d slots, %d parts before a point kept)",
        used, nbef);
    close_win(&s, &w);
  }

  printf("[7] the memory cues\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P[3] = {40 * R, 70 * R, 90 * R};
    mdj_pcm_set_cues(&w, P, 3, 1);
    settle_at(&w, 10 * R);
    int a = slot_of(&w, P[0]), b = slot_of(&w, P[1]), c = slot_of(&w, P[2]);
    uint64_t s0 = n_seek;
    w.want = P[1];
    w.seek_req = 1;
    mdj_pcm_fill_step(&w);
    int rec = w.kind == MDJ_PCM_K_RECENTRE && n_seek > s0;
    CHECK(
        whole(&w, a) && w.cue[a].len == w.after && (w.cue[b].valid & 1) && (w.cue[c].valid & 1) &&
            w.cue[b].len == w.preroll && w.cue[c].len == w.preroll && !w.bef[b].buf && !w.bef[c].buf && rec,
        "the CUE point at 40 s keeps 4 s before it and 1 s from it (%u frames, since Q218); the memory cues at 70 and 90 s their part from the point on only (%u frames, nothing before them), as before; a jump onto one re-centres as before",
        w.cue[a].len, w.cue[b].len);
    close_win(&s, &w);
  }

  printf("[8] a big backspin safe (mdj_pcm_backspin_ready: the VINYL lights)\n");
  {
    mdj_src_t s;
    memset(&s, 0, sizeof s);
    s.rate = R;
    s.total = 300 * R;
    mdj_pcm_t w;
    int ok = 0, n = 0;
    if (!mdj_pcm_init(&w, &s, 60, 20)) {
      w.seek_req = 0;
      /* 11.99 s behind */
      w.base = 100 * R;
      w.len = 40 * R;
      w.want = w.base + 12 * R - 1;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* 12 s */
      w.want = w.base + 12 * R;
      n++;
      ok += mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* 2 s ... */
      w.want = w.base + 2 * R;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* ... the loop's in-point in the window */
      n++;
      ok += mdj_pcm_backspin_ready(&w, 101 * R) && mdj_pcm_backspin_ready(&w, 100 * R) &&
            !mdj_pcm_backspin_ready(&w, 99 * R);
      /* the track's start */
      w.base = 0;
      w.len = 10 * R;
      w.want = R;
      n++;
      ok += mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* a re-centre pending */
      w.base = 100 * R;
      w.len = 40 * R;
      w.want = 130 * R;
      w.seek_req = 1;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* outside */
      w.seek_req = 0;
      w.want = 150 * R;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      w.want = 90 * R;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      /* empty */
      w.len = 0;
      w.want = 100 * R;
      n++;
      ok += !mdj_pcm_backspin_ready(&w, MDJ_PCM_NOPIN);
      mdj_pcm_free(&w);
    }
    s.rate = 192000;
    s.total = 300 * 192000ll;
    mdj_pcm_t v;
    int ok2 = 0;
    if (!mdj_pcm_init(&v, &s, 60, 20)) {
      v.seek_req = 0;
      v.base = 100 * 192000u;
      v.len = 10 * 192000u;
      v.want = v.base + 5 * 192000u - 1;
      ok2 += !mdj_pcm_backspin_ready(&v, MDJ_PCM_NOPIN);
      v.want++;
      ok2 += mdj_pcm_backspin_ready(&v, MDJ_PCM_NOPIN);
      mdj_pcm_free(&v);
    }
    CHECK(
        ok == n && n == 9 && ok2 == 2,
        "44.1 kHz: 11.99 s decoded behind not safe, 12 s safe, 2 s not; the active loop's in-point in the window (at or above its bottom) safe; the window from the track's start safe; a re-centre pending, the playhead past or under the window, an empty window not; 192 kHz: safe from its 5 s margin (%d of %d, %d of 2)",
        ok, n, ok2);
  }

  printf("[9] a before part that cannot be kept (test player 6f's check, M2)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t A = 80 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    g_bad0 = 78 * R;
    g_bad1 = 78 * R + 1000;
    n_short = 0;
    w.want = 10 * R;
    w.seek_req = 1;
    int k = run_idle(&w, 20000);
    int i = slot_of(&w, A);
    uint32_t sp = i >= 0 ? w.cue_pt[i] : 0;
    int none = i >= 0 && (w.cue[i].valid & 1) && w.aft_n[i] && w.bef[i].at == sp && w.bef[i].start == sp &&
               !w.bef[i].len && !w.bef[i].buf && !w.bef[i].cap && w.cue_done_gen == w.cue_gen;
    uint64_t sh = n_short;
    /* (idle stays idle: nothing started again) */
    int k2 = run_idle(&w, 100);
    g_bad0 = g_bad1 = 0;
    uint64_t s0 = n_seek;
    w.want = A;
    w.seek_req = 1;
    mdj_pcm_fill_step(&w);
    int rec = w.kind == MDJ_PCM_K_RECENTRE && n_seek > s0 && win_is_src(&w);
    uint32_t B = 95 * R;
    mdj_pcm_set_cues(&w, &B, 1, 1);
    settle_at(&w, 10 * R);
    int j = slot_of(&w, B);
    int again = whole(&w, j) && buf_is_src(w.bef[j].buf, w.bef[j].start, w.bef[j].len);
    CHECK(
        k < 20000 && none && sh >= 1 && k2 == 0 && rec && again,
        "a stretch 2 s before the hot cue at 80 s decodes 100 frames short: the decoder idle after %d steps (%llu short decode%s), the point marked none kept (nothing held, its buffer freed), nothing started again; a jump onto it re-centres as before; moved to 95 s: built whole",
        k, (unsigned long long)sh, sh == 1 ? "" : "s");
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P[2] = {40 * R, 80 * R};
    mdj_pcm_set_cues(&w, P, 1, 1);
    settle_at(&w, 10 * R);
    int a = slot_of(&w, P[0]);
    int wa = whole(&w, a) && w.bef[a].buf;
    /* the hot cue at 80 s set: no memory for its 4 s before it */
    g_refuse = (size_t)w.before * 4;
    n_refused = 0;
    mdj_pcm_set_cues(&w, P, 2, 2);
    int k = run_idle(&w, 20000);
    int b = slot_of(&w, P[1]);
    uint32_t sb = b >= 0 ? w.cue_pt[b] : 0;
    int none = b >= 0 && (w.cue[b].valid & 1) && w.bef[b].at == sb && w.bef[b].start == sb && !w.bef[b].len &&
               !w.bef[b].buf && w.bef_nomem == 1 && n_refused == 1 && w.cue_done_gen == w.cue_gen && whole(&w, a);
    /* the hot cue at 40 s deleted */
    mdj_pcm_set_cues(&w, &P[1], 1, 1);
    int held = w.bef[a].buf != 0;
    int k2 = run_idle(&w, 20000);
    int freed = !w.bef[a].buf && !w.bef[a].cap;
    g_refuse = 0;
    uint32_t C = 81 * R;
    mdj_pcm_set_cues(&w, &C, 1, 1);
    settle_at(&w, 10 * R);
    int again = whole(&w, slot_of(&w, C));
    CHECK(
        wa && k < 20000 && none && held && k2 < 20000 && freed && again,
        "no memory for the 4 s before a hot cue at 80 s: the decoder idle after %d steps, the point marked none kept, the refusal counted once (%u; %llu allocation%s refused); the hot cue at 40 s deleted: its part before it freed at the next idle step; memory there again and the cue moved to 81 s: built whole",
        k, w.bef_nomem, (unsigned long long)n_refused, n_refused == 1 ? "" : "s");
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t A = 80 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    settle_at(&w, 10 * R);
    int i = slot_of(&w, A);
    int was = whole(&w, i) && w.bef[i].buf;
    /* moved to the track's very start: its slot keeps its buffer */
    uint32_t Z = 4;
    mdj_pcm_set_cues(&w, &Z, 1, 1);
    int j = slot_of(&w, Z);
    int held = j >= 0 && w.bef[j].buf != 0;
    int k = run_idle(&w, 20000);
    int freed = j >= 0 && (w.cue[j].valid & 1) && w.cue[j].start == 0 && !w.bef[j].buf && !w.bef[j].cap &&
                w.cue_done_gen == w.cue_gen;
    CHECK(
        was && held && k < 20000 && freed,
        "a hot cue at 80 s, its 4 s before it whole, moved to the track's very start (nothing before it to keep): its part from the point on built there, the buffer of the part before its old point freed at the next idle step (%d step%s)",
        k, k == 1 ? "" : "s");
    close_win(&s, &w);
  }

  printf("[10] the write orders a reader relies on (test player 6f's check, low 5)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t A = 80 * R;
    mdj_pcm_set_cues(&w, &A, 1, 1);
    settle_at(&w, 10 * R);
    int i = slot_of(&w, A);
    int built = whole(&w, i);
    bar_w = &w;
    bar_win = 1;
    bar_bad = 0;
    w.want = A;
    w.seek_req = 1;
    int n = mdj_pcm_fill_step(&w);
    bar_win = 0;
    bar_w = 0;
    int seen = w.kind == MDJ_PCM_K_COPY && n > 0 && win_is_src(&w);
    CHECK(
        built && seen && !bar_bad,
        "the copy at a far jump onto the hot cue at 80 s (the window at 10 s): at each of its barriers the window holds only the source's frames at their places (%d state%s with other frames): emptied before its base moves",
        bar_bad, bar_bad == 1 ? "" : "s");
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P[3] = {30 * R, 60 * R, 90 * R};
    mdj_pcm_set_cues(&w, P, 3, 3);
    settle_at(&w, 10 * R);
    int v0[MDJ_PCM_NCUE];
    uint32_t p0[MDJ_PCM_NCUE];
    for (int k = 0; k < MDJ_PCM_NCUE; k++) {
      v0[k] = w.cue[k].valid;
      p0[k] = w.cue_pt[k];
    }
    /* two points gone, two new: their slots reused */
    uint32_t Q[3] = {30 * R, 75 * R, 100 * R};
    bar_w = &w;
    bar_cues = 1;
    bar_n = 0;
    mdj_pcm_set_cues(&w, Q, 3, 3);
    bar_cues = 0;
    bar_w = 0;
    int bad = 0, moved = 0;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
      if (w.cue[k].valid == v0[k])
        continue;
      if (w.cue_pt[k] != p0[k])
        moved++;
      for (int t = 0; t < bar_n; t++)
        if (bar_v[t][k] == w.cue[k].valid && bar_pt[t][k] != w.cue_pt[k])
          bad++;
    }
    CHECK(
        moved == 2 && bar_n >= 6 && !bad,
        "two hot cues moved (two points gone, two new ones in their slots): in each of the %d states between the main loop's stores, no slot's final generation beside a point other than its final one (%d): the point written before the state",
        bar_n, bad);
    close_win(&s, &w);
  }

  printf("[11] the 1 s kept from the CUE point and each hot cue (test player 6f2, DECISIONS Q217; 1 s since Q218)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    uint32_t P[3] = {40 * R, 70 * R, 90 * R};
    mdj_pcm_set_cues(&w, P, 3, 2);
    settle_at(&w, 10 * R);
    int a = slot_of(&w, P[0]), b = slot_of(&w, P[1]), c = slot_of(&w, P[2]);
    int sized = whole(&w, a) && whole(&w, b) && (w.cue[c].valid & 1) && w.cue[a].len == w.after &&
                w.cue[b].len == w.after && w.cue[c].len == w.preroll && w.aft_cap[a] == w.after &&
                w.aft_cap[b] == w.after && !w.aft_cap[c] && buf_is_src(w.cue[a].buf, w.cue[a].start, w.cue[a].len) &&
                buf_is_src(w.cue[b].buf, w.cue[b].start, w.cue[b].len);
    /* the memory cue at 90 s named as a hot cue too */
    uint32_t Q[4] = {40 * R, 70 * R, 90 * R, 90 * R};
    mdj_pcm_set_cues(&w, Q, 4, 3);
    int c2 = slot_of(&w, P[2]);
    int inv = c2 == c && !(w.cue[c].valid & 1);
    settle_at(&w, 10 * R);
    int grown = whole(&w, c) && w.cue[c].len == w.after && w.aft_cap[c] == w.after &&
                buf_is_src(w.cue[c].buf, w.cue[c].start, w.cue[c].len);
    /* the hot cue there gone, the memory cue stays */
    mdj_pcm_set_cues(&w, P, 3, 2);
    int inv2 = slot_of(&w, P[2]) == c && !(w.cue[c].valid & 1);
    settle_at(&w, 10 * R);
    int shrunk = (w.cue[c].valid & 1) && w.cue[c].len == w.preroll && !w.aft_cap[c] && !w.bef[c].buf &&
                 buf_is_src(w.cue[c].buf, w.cue[c].start, w.cue[c].len);
    /* the hot cue at 70 s and the memory cue deleted */
    mdj_pcm_set_cues(&w, P, 1, 1);
    int held = w.aft_cap[b] == w.after;
    run_idle(&w, 100);
    int back = w.cue_prio[b] < 0 && !w.aft_cap[b] && w.cue[b].buf;
    CHECK(
        sized && inv && grown && inv2 && shrunk && held && back,
        "44.1 kHz: the CUE point at 40 s and the hot cue at 70 s built 1 s long (%u frames), the memory cue at 90 s %u frames, as before; the memory cue named as a hot cue too: its slot invalid at once, built again 1 s long; the hot cue there gone: invalid, built again %u frames long, its buffer the pre-roll's size again; the hot cue at 70 s deleted: its slot's buffer the pre-roll's size at the next idle step",
        w.after, w.preroll, w.cue[c].len);
    uint32_t H[9];
    int most = 0, bad = 0;
    uint64_t rng = 12345;
    for (int round = 0; round < 40; round++) {
      for (int k = 0; k < 9; k++) {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        H[k] = (uint32_t)(5 + (rng >> 33) % 100) * R + (uint32_t)k * 1000;
      }
      mdj_pcm_set_cues(&w, H, 9, round % 3 == 2 ? 4 : 9);
      for (int k = 0; k < (round % 2 ? 30 : 3); k++)
        mdj_pcm_fill_step(&w);
      int big = 0, need = 0;
      for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
        if (w.aft_cap[k])
          big++;
        if (w.cue_prio[k] >= 0 && w.cue_bw[k])
          need++;
      }
      if (big > most)
        most = big;
      if (big > 9)
        bad++;
    }
    settle_at(&w, 10 * R);
    int b9 = 0;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++)
      if (w.aft_cap[k])
        b9++;
    mdj_pcm_set_cues(&w, H, 9, 4);
    settle_at(&w, 10 * R);
    int big = 0, need = 0;
    for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++) {
      if (w.aft_cap[k])
        big++;
      if (w.cue_prio[k] >= 0 && w.cue_bw[k])
        need++;
    }
    CHECK(
        !bad && most <= 9 && b9 == 9 && big == need && need == 4,
        "hot cues moved about 40 times (nine points a time, some rounds four of them hot cues, a few decoder steps between): never more than nine 1 s buffers (at most %d); once idle one for each point that needs one: %d for nine hot cues, then %d for four (%d needed)",
        most, b9, big, need);
    close_win(&s, &w);
  }
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    g_refuse = (size_t)w.after * 4;
    n_refused = 0;
    uint32_t Z = 50 * R;
    mdj_pcm_set_cues(&w, &Z, 1, 1);
    settle_at(&w, 10 * R);
    g_refuse = 0;
    int z = slot_of(&w, Z);
    CHECK(
        whole(&w, z) && w.cue[z].len == w.preroll && !w.aft_cap[z] && n_refused >= 1,
        "no memory for a 1 s buffer (the allocator refusing its size, %llu time%s): the CUE point's part from it the pre-roll's %u frames, as before, and whole",
        (unsigned long long)n_refused, n_refused == 1 ? "" : "s", w.cue[z].len);
    close_win(&s, &w);
  }
  {
    char p96[600];
    snprintf(p96, sizeof p96, "%s/pr_96000.wav", argv[1]);
    int ok = 0;
    uint32_t lo = 0, hi = 0, len = 0, pre = 0;
    if (!wav_write(p96, 96000, 40 * 96000, pat)) {
      mdj_src_t s;
      mdj_pcm_t w;
      if (!open_win(p96, &s, &w)) {
        uint32_t A = 25 * 96000;
        mdj_pcm_set_cues(&w, &A, 1, 1);
        settle_at(&w, 2 * 96000);
        int i = slot_of(&w, A);
        len = i >= 0 ? w.cue[i].len : 0;
        pre = w.preroll;
        w.want = A;
        w.seek_req = 1;
        int n = mdj_pcm_fill_step(&w);
        lo = w.base;
        hi = w.base + w.len;
        ok = whole(&w, i) && len == w.preroll && w.after == w.preroll && !w.aft_cap[i] && n > 0 &&
             w.kind == MDJ_PCM_K_COPY && lo == A - 8 - w.before && hi == A - 8 + w.preroll && win_is_src(&w);
        close_win(&s, &w);
      }
      remove(p96);
    }
    CHECK(
        ok,
        "96 kHz: the hot cue at 25 s keeps its part from it as before (%u frames: 0.544 s, the pre-roll's, DECISIONS Q144), the copy at a far jump onto it [%.3f, %.3f) s",
        len, (double)lo / 96000, (double)hi / 96000);
    (void)pre;
  }

  printf(
      "[12] the main loop's cue changes with the decoder run after any one of its stores (release A60's review, its low L1)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    settle_at(&w, 10 * R);
    const uint32_t P = 30 * R, Q = 60 * R;
    /* the review's two cases (demo/bw) */
    const cl_t hot = {{P}, 1, 1}, mem = {{P}, 1, 0}, both = {{P, Q}, 2, 2}, qhot = {{Q, P}, 2, 1},
               phot = {{P, Q}, 2, 2};
    int runs = 0, bad = 0, st = 0;
    const char *first = "";
    for (int dir = 0; dir < 2; dir++) {
      const cl_t *a = dir ? &mem : &hot, *b = dir ? &qhot : &both, *c = dir ? &phot : &qhot;
      cue_run(&w, a, b, 3, c, INT32_MAX, 0, &st);
      for (int at = 0; at < st; at++) {
        runs++;
        if (!cue_run(&w, a, b, 3, c, at, 0, 0)) {
          if (!bad)
            first = dir ? "a memory cue made a hot cue" : "a hot cue made a memory cue";
          bad++;
        }
      }
    }
    CHECK(
        runs == 2 * 7 && !bad,
        "a hot cue at 30 s made a memory cue, and a memory cue there made a hot cue, while the decoder still builds a second point at 60 s: the decoder run until it idles after each of the main loop's %d stores in turn, then every slot as its point needs (the kind's part, the source's frames, the parts before whole, one 1 s buffer a hot cue): %d of %d runs not%s%s",
        runs / 2, bad, runs, bad ? ", the first: " : "", first);
    /* (the review's harness, demo/sc: random lists over six points) */
    static const uint32_t POOL[6] = {20 * R, 30 * R, 40 * R, 50 * R, 60 * R, 70 * R};
    uint32_t g = 2026;
    int runs2 = 0, bad2 = 0, scen = 0, kinds = 0;
    for (int sc = 0; sc < 24; sc++) {
      cl_t l[3];
      for (int j = 0; j < 3; j++) {
        g = g * 1664525u + 1013904223u;
        l[j].n = 1 + (int)((g >> 8) % 4);
        int used[6] = {0};
        for (int k = 0; k < l[j].n; k++) {
          int x;
          do {
            g = g * 1664525u + 1013904223u;
            x = (int)((g >> 8) % 6);
          } while (used[x]);
          used[x] = 1;
          l[j].f[k] = POOL[x];
        }
        g = g * 1664525u + 1013904223u;
        l[j].nb = (int)((g >> 8) % (uint32_t)(l[j].n + 1));
      }
      g = g * 1664525u + 1013904223u;
      int pre = (int)((g >> 8) % 4);
      /* a point kept, its kind changed */
      for (int k = 0; k < l[2].n; k++)
        for (int j = 0; j < l[1].n; j++)
          if (l[2].f[k] == l[1].f[j] && (k < l[2].nb) != (j < l[1].nb)) {
            kinds++;
            k = l[2].n;
            break;
          }
      cue_run(&w, &l[0], &l[1], pre, &l[2], INT32_MAX, 0, &st);
      scen++;
      for (int at = 0; at < st; at++)
        for (int q = 0; q < 2; q++) {
          runs2++;
          if (!cue_run(&w, &l[0], &l[1], pre, &l[2], at, q ? 0 : 1, 0))
            bad2++;
        }
    }
    CHECK(
        !bad2 && runs2 >= 500 && kinds >= 5,
        "%d random changes of lists of one to four points over six (%d of them keeping a point whose kind changes), the decoder run one step or until it idles after each of the main loop's stores in turn: every slot as its point needs once idle in all %d runs (%d not)",
        scen, kinds, runs2, bad2);
    close_win(&s, &w);
  }

  printf("[13] no SCHED_FIFO for the audio thread: no buffer it reads is freed (release A60's review, its low L2)\n");
  {
    mdj_src_t s;
    mdj_pcm_t w;
    if (open_win(g_path, &s, &w)) {
      CHECK(0, "the source opens");
      return verdict();
    }
    static volatile int fifo;
    w.rt = &fifo;
    settle_at(&w, 10 * R);
    int ok[3] = {0, 0, 0};
    uint64_t freed[3] = {0, 0, 0};
    for (int v = 0; v < 3; v++) {
      /* not asked yet, refused (EPERM), granted */
      fifo = v == 0 ? 0 : v == 1 ? -1 : 1;
      uint32_t P[3] = {40 * R, 70 * R, 90 * R}, M[3] = {40 * R, 70 * R, 90 * R};
      mdj_pcm_set_cues(&w, 0, 0, 0);
      run_idle(&w, 400000);
      free_w = (struct mdj_pcm *)&w;
      n_cue_freed = 0;
      mdj_pcm_set_cues(&w, P, 3, 2);
      settle_at(&w, 10 * R);
      int a = slot_of(&w, P[0]), c = slot_of(&w, P[2]);
      int16_t *cb = w.cue[c].buf;
      int sized = whole(&w, a) && w.cue[a].len == (v == 2 ? w.after : w.preroll) && w.cue[c].len == w.preroll;
      /* the memory cue a hot cue too */
      mdj_pcm_set_cues(&w, M, 3, 3);
      settle_at(&w, 10 * R);
      int grown =
          (w.cue[c].valid & 1) && w.cue[c].len == (v == 2 ? w.after : w.preroll) && (v == 2 || w.cue[c].buf == cb);
      mdj_pcm_set_cues(&w, M, 3, 2);
      settle_at(&w, 10 * R);
      int back = (w.cue[c].valid & 1) && w.cue[c].len == w.preroll;
      uint32_t H[9];
      uint64_t rng = 4242;
      for (int round = 0; round < 20; round++) {
        for (int k = 0; k < 9; k++) {
          rng = rng * 6364136223846793005ull + 1442695040888963407ull;
          H[k] = (uint32_t)(5 + (rng >> 33) % 100) * R + (uint32_t)k * 1000;
        }
        mdj_pcm_set_cues(&w, H, 9, round % 3 == 2 ? 4 : 9);
        for (int k = 0; k < (round % 2 ? 30 : 3); k++)
          mdj_pcm_fill_step(&w);
      }
      settle_at(&w, 10 * R);
      int big = 0;
      for (int k = 0; k < MDJ_PCM_SHADOW_SLOT; k++)
        big += w.aft_cap[k] != 0;
      mdj_pcm_set_cues(&w, 0, 0, 0);
      run_idle(&w, 400000);
      freed[v] = n_cue_freed;
      free_w = 0;
      ok[v] = sized && grown && back && (v == 2 ? freed[v] > 0 && big > 0 : freed[v] == 0 && big == 0);
    }
    CHECK(
        ok[0] && ok[1] && ok[2],
        "its SCHED_FIFO not asked yet, then refused: the CUE point and the hot cues built 0.544 s long, a memory cue made a hot cue keeps its buffer, hot cues moved 20 times and all deleted: no buffer of a cue slot freed (%llu, %llu), no 1 s buffer; granted: 1 s, the buffers resized as before (%llu freed)",
        (unsigned long long)freed[0], (unsigned long long)freed[1], (unsigned long long)freed[2]);
    close_win(&s, &w);
  }

  remove(g_path);
  remove(g_mp3);
  return verdict();
}

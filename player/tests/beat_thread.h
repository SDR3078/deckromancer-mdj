/* beat_thread.h — what plnet_test and beatwait_test share: a beat posted to the beat thread (src/dj/mdj_plnet.h,
 * included before this), its arrival at the other side, and how far from its time it has left.
 *
 * That distance is the thread's own. On a busy machine a thread that wakes in time still waits for a processor, and the
 * kernel counts for how long (/proc/self/task/ID/schedstat). What it counts from right before the beat's time is taken
 * off, and nothing from before that: such a wait makes no beat late. So a busy machine fails nothing here, and a thread
 * that comes late by itself is late here as anywhere.
 *
 * For that the test looks at the count right before the beat's time. On one processor it cannot, where the beat thread
 * goes before it and reads the clock until then. Its last look is as good there, if the beat thread has had the
 * processor ever since: the kernel counts too how long a thread has run.
 *
 * A beat that says nothing about the thread is thrown away and asked for again: the test itself was too late, or the
 * thread was kept so long that it dropped the beat. The last lines say how many. */
#include <fcntl.h>
#include "check.h"

static int timing = 1; /* (0: --no-timing) */
/* a time, the thread's own: only printed with --no-timing, for code that is made slower than itself */
#define TCHECK(cond, msg, ...)                     \
  do {                                             \
    if (timing || (cond))                          \
      CHECK(cond, msg, ##__VA_ARGS__);             \
    else                                           \
      printf("  (late) " msg "\n", ##__VA_ARGS__); \
  } while (0)
/* a time by the wall's clock, which a busy machine is enough to fail: it says so */
#define WALL_CHECK(cond, msg, ...)                                                                      \
  do {                                                                                                  \
    if (timing && !(cond))                                                                              \
      CHECK(0, "(about time itself: a busy machine is enough to fail it, ask it again by itself) " msg, \
            ##__VA_ARGS__);                                                                             \
    else                                                                                                \
      TCHECK(cond, msg, ##__VA_ARGS__);                                                                 \
  } while (0)

/* so long a thread of this process has run, and so long this machine has kept it waiting for a processor, us. (0 where
 * the kernel does not count it) */
typedef struct {
  int64_t ran, waited;
} counted_t;

static counted_t counted(int tid) {
  counted_t c = {0, 0};
  char path[64], s[96] = "";
  unsigned long long ran, waited;
  snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", tid);
  const int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return c;
  if (read(fd, s, sizeof s - 1) > 0 && sscanf(s, "%llu %llu", &ran, &waited) == 2) {
    c.ran = (int64_t)(ran / 1000);
    c.waited = (int64_t)(waited / 1000);
  }
  close(fd);
  return c;
}

/* the beats that the thread has done with, each sent or dropped as too late */
static uint32_t done_with(mdj_plnet_t *n) {
  return MDJ_LOAD(n->beats_sent) + MDJ_LOAD(n->beats_dropped);
}

/* until it has done with so many. 0: not in half a minute, and that is no busy machine */
static int until_done_with(mdj_plnet_t *n, uint32_t so_many) {
  for (int i = 0; i < 100000 && (int32_t)(done_with(n) - so_many) < 0; i++)
    usleep(300);
  return (int32_t)(done_with(n) - so_many) >= 0;
}

/* wait up to ms for a datagram on port k; its arrival (kernel time) in *t, length returned (0: none) */
static int wait_rx(mdj_plnet_t *n, int k, uint8_t *buf, int64_t *t, int ms) {
  uint32_t ip;
  int64_t until = mdj_now_us() + ms * 1000ll;
  do {
    int r = mdj_plnet_rx(n, k, buf, MDJ_PL_MAXPKT, &ip, t);
    if (r > 0)
      return r;
    usleep(200);
  } while (mdj_now_us() < until);
  return 0;
}

static int beat(uint8_t *o, int no) {
  mdj_pl_beat_t b;
  memset(&b, 0, sizeof b);
  b.dev = 1;
  b.beat_in_bar = (uint8_t)(no % 4 + 1);
  b.next_beat = 468;
  b.pitch = 0x100000;
  b.bpm100 = 12800;
  return mdj_pl_enc_beat(o, "beat thread", &b);
}

static int beat_no(const uint8_t *p) {
  return p[0x5c];
}

/* the beats that have arrived more than 1 ms and more than 5 ms from their times, whoever made them late; and how long
 * the machine has kept the thread waiting for a processor while beats_from_their_times had its beats: once at most, and
 * in all */
static uint32_t past_1ms, past_5ms;
static int64_t kept_most, kept_in_all;

/* the beats thrown away: the test was too late with its post, its cancel or its look at the count; the machine kept the
 * thread so long that it dropped the beat */
static uint32_t thrown_test, thrown_kept;

static int thrown_away(int test_late, int kept) {
  thrown_test += test_late;
  thrown_kept += !test_late && kept;
  return test_late || kept;
}

static void say_thrown_away(void) {
  printf("  (thrown away and asked for again: %u beats that this test posted, cancelled or looked at too late, %u "
         "dropped after the machine had kept the thread waiting)\n",
         thrown_test, thrown_kept);
}

/* the last look at the count that says what the machine did to a beat for `due`: 1 if there was one, right before the
 * beat's time or right before the beat thread took the processor and kept it until then. (That the kernel has counted
 * no wait since would not do: a virtual machine that stood still as a whole counts none) */
static int look_before(mdj_plnet_t *A, int64_t due, counted_t *last) {
  int64_t looked = 0;
  while (looked < due - 400) {
    const int64_t from = mdj_now_us();
    const counted_t c = counted(MDJ_LOAD(A->tid));
    const int64_t at = mdj_now_us();
    /* (counted again: the beat thread may have come between the count and the clock) */
    if (at >= due)
      return looked && at - looked - (counted(MDJ_LOAD(A->tid)).ran - last->ran) <= 400;
    *last = c;
    looked = from;
    usleep(100);
  }
  return 1;
}

/* a beat for so many us from now, from A to B: how far from its time it has left by the thread's own doing, us. -1: it
 * never came. *posts counts how often it was posted */
static int64_t beat_from_its_time(mdj_plnet_t *A, mdj_plnet_t *B, int no, int ahead, int *posts) {
  uint8_t o[MDJ_PL_MAXPKT], in[MDJ_PL_MAXPKT];
  for (int i = 0; i < 200; i++) {
    /* (its number is known once it runs) */
    for (int k = 0; k < 30000 && !MDJ_LOAD(A->tid); k++)
      usleep(1000);
    const uint32_t before = done_with(A), sent = MDJ_LOAD(A->beats_sent);
    const int64_t kept = counted(MDJ_LOAD(A->tid)).waited, due = mdj_now_us() + ahead;
    int64_t t = 0;
    counted_t last = {0, 0};
    const int n = beat(o, no);
    mdj_plnet_beat_post(A, o, n, due);
    ++*posts;
    const int in_time = look_before(A, due, &last);
    if (!until_done_with(A, before + 1))
      return -1;
    const int64_t now = counted(MDJ_LOAD(A->tid)).waited, machines = now - last.waited;
    kept_in_all += now - kept;
    if (now - kept > kept_most)
      kept_most = now - kept;
    const int came = wait_rx(B, 1, in, &t, 200) == n && beat_no(in) == no % 4 + 1;
    const int64_t d = t > due ? t - due : due - t;
    past_1ms += came && d > 1000;
    past_5ms += came && d > 5000;
    /* (dropped: more than 20 ms late, and was that the machine's doing?) */
    const int dropped = MDJ_LOAD(A->beats_sent) == sent;
    if (!thrown_away(!in_time, dropped && machines >= 10000))
      return dropped ? MDJ_PLNET_LATE_US : !came ? -1 : d > machines ? d - machines : 0;
  }
  return -1;
}

/* so many beats (16 at most), posted `ahead` us before their times and each `more` further: how many came, the middle
 * and the greatest of their distances (-1: none) */
static int beats_from_their_times(mdj_plnet_t *A, mdj_plnet_t *B, int many, int ahead, int more, int64_t *median,
                                  int64_t *worst, int *posts) {
  int64_t d[16];
  int got = 0;
  *posts = 0;
  kept_most = kept_in_all = 0;
  for (int i = 0; i < many; i++) {
    const int64_t x = beat_from_its_time(A, B, i, ahead + i * more, posts);
    int k = got;
    if (x < 0)
      continue;
    for (; k > 0 && d[k - 1] > x; k--)
      d[k] = d[k - 1];
    d[k] = x;
    got++;
  }
  *median = got ? d[(got - 1) / 2] : -1;
  *worst = got ? d[got - 1] : -1;
  return got;
}
